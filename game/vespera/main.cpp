#include "core/engine.h"
#include "core/fixed_step.h"
#include "platform/window.h"
#include "platform/gamepad.h"
#include "input/input.h"
#include "render/renderer.h"
#include "render/render_packet.h"
#include "ui/imgui_platform.h"

#include <clean-core/record/log.hh>
#include <clean-core/record/domain.hh>
#include <clean-core/common/time.hh>
#include <clean-core/error/optional.hh>
#include <clean-core/error/result.hh>
#include <clean-core/platform/environment.hh>
#include <clean-core/string/from_string.hh>
#include <clean-core/string/string_view.hh>
#include <clean-core/thread/thread.hh>
#include <clean-core/thread/async_thread_pool.hh>

#include <shaped-graphics/backends/vulkan/vulkan_context.hh>

#include <imgui/imgui.h>
#include <imgui/imgui_sc.hh> // InputText with cc::string

constexpr double k_sim_step_secs = 1.0 / 120.0; // aim for 120 fps (placeholder)
constexpr int    k_exit_no_gpu   = 77;

#ifdef CC_DEBUG
    constexpr bool k_validation = true;
#else
    constexpr bool k_validation = false; // Release and RelWithDebInfo builds
#endif

cc::result<cc::optional<int>> parse_arg_exit_after_steps(
    int argc,
    char* argv[],
    int i
) {
    if (argv[i] != cc::string_view("--exit-after-steps"))
        return cc::optional<int>{}; // not our flag, indicate success with no value

    if (i + 1 >= argc)
        return cc::error("Missing argument for --exit-after-steps");

    auto num_steps = cc::from_string<int>(argv[i + 1]);
    if (!num_steps.has_value())
        return cc::error(cc::format("--exit-after-steps failed to parse '{}'", argv[i + 1]));

    return num_steps;
}

int main(int argc, char* argv[]) {
    using vespera::core::Engine;
    using vespera::core::FixedStep;
    using vespera::platform::WindowDesc;
    using vespera::platform::Window;
    using vespera::platform::Gamepad;
    using vespera::input::InputState;
    using vespera::input::ButtonState;
    using vespera::input::e_Key;
    using vespera::input::e_MouseButton;
    using vespera::input::e_GamepadButton;
    using vespera::render::Renderer;
    using vespera::ui::ImGuiPlatform;

    Engine engine;

    const cc::scoped_async_homes homes; // use default settings (auto-assign compute_workers, no io_workers, don't linger)

    cc::rec::g_default_domain.set_enabled(cc::rec::level::debug, true); // enable debug logging for the default domain

    cc::optional<int> exit_after_steps;

    CC_LOG_INFO("Vespera {}", VESPERA_VERSION);

    // NOTE not super clean, but this will work while we only have a single
    //      commandline flag with a positional argument directly after it
    for (int i = 0; i < argc; ++i) {
        if (!exit_after_steps.has_value()) {
            auto parse_result = parse_arg_exit_after_steps(argc, argv, i);

            if (parse_result.has_error()) {
                CC_LOG_ERROR("{}", parse_result.error());
                return 2;
            }

            exit_after_steps = parse_result.value();
        }
    }

    // read from the environment
    const auto require_gpu = cc::environment_variable("VESPERA_REQUIRE_GPU");
    const int exit_no_gpu =
        require_gpu.has_value() &&
        require_gpu.value() == "1" ?
        1 :
        k_exit_no_gpu;

    WindowDesc desc;
    auto window_create_result = Window::create(desc);
    InputState input;
    Gamepad    gamepad;
    FixedStep  stepper(k_sim_step_secs);

    if (!window_create_result.has_value()) {
        CC_LOG_ERROR("Failed to create window: {}", window_create_result.error());
        return 1;
    }

    auto window = std::move(window_create_result.value());

    auto client_size = window.client_size();
    CC_LOG_INFO("Window created: {}x{}", client_size[0], client_size[1]);

    sg::backend::vulkan::vulkan_config vk_config;
    vk_config.enable_validation_layers = k_validation;

    auto ctx_result = sg::create_vulkan_context(vk_config);

    if (!ctx_result.has_value()) {
        CC_LOG_ERROR("Failed to create vulkan context: {}", ctx_result.error());
        return exit_no_gpu; // bit of an assumption here, but probable
    }

    auto ctx = std::move(ctx_result.value());

    ImGuiPlatform imgui;
    cc::string    ui_text;

#ifdef CC_DEBUG
    // ? set_message_callback

#endif

    auto renderer_result = Renderer::create(ctx, window);
    if (!renderer_result.has_value()) {
        CC_LOG_ERROR("Failed to create Renderer: {}", renderer_result.error());
        return 1;
    }
    auto renderer = std::move(renderer_result.value());

    auto game_step = [&window, &imgui](const InputState& input) {
        if (input.m_Keyboard[e_Key::escape].m_Pressed &&
            !imgui.wants_keyboard() // don't exit on escape while we're typing in a textfield
        )
            window.close();

        // go through the full input state and report presses, releases, axes and triggers
        // NOTE this is very temporary, because it really spams messages across the console
        //      it's still useful for hand-checking the input handling stack
        const auto& keys    = input.m_Keyboard;
        const auto& mouse   = input.m_Mouse;
        const auto& gamepad = input.m_Gamepad;

        keys.for_all_keys([](e_Key k, const ButtonState& state) {
            if (state.m_Pressed)
                CC_LOG_DEBUG("Key pressed: {}", k);
            if (state.m_Released)
                CC_LOG_DEBUG("Key released: {}", k);
        });

        mouse.for_all_buttons([](e_MouseButton b, const ButtonState& state) {
            if (state.m_Pressed)
                CC_LOG_DEBUG("Mouse button pressed: {}", b);
            if (state.m_Released)
                CC_LOG_DEBUG("Mouse button released: {}", b);
        });

        // prevent spammy output by only reporting mouse positions when the mouse moves
        if (
            mouse.m_Delta[0] != 0.0 ||
            mouse.m_Delta[1] != 0.0
        ) {
            CC_LOG_DEBUG("Mouse position: ({}, {})", mouse.m_Position[0], mouse.m_Position[1]);
            CC_LOG_DEBUG("Mouse delta: ({}, {})",    mouse.m_Delta[0],    mouse.m_Delta[1]);

        }

        if (mouse.m_WheelDelta != 0.0)
            CC_LOG_DEBUG("Mouse wheel: {}", mouse.m_WheelDelta);

        // only report gamepad if it's connected
        if (gamepad.m_Connected) {
            gamepad.for_all_buttons([](e_GamepadButton b, const ButtonState& state) {
                if (state.m_Pressed)
                    CC_LOG_DEBUG("Gamepad button pressed: {}", b);
                if (state.m_Released)
                    CC_LOG_DEBUG("Gamepad button released: {}", b);
            });

            // prevent spammy output by only reporting axes that are out of the deadzone
            if (gamepad.m_LeftStick != tg::vec2f::zero)
                CC_LOG_DEBUG("Gamepad left stick: ({}, {})", gamepad.m_LeftStick[0], gamepad.m_LeftStick[1]);
            if (gamepad.m_RightStick != tg::vec2f::zero)
                CC_LOG_DEBUG("Gamepad right stick: ({}, {})", gamepad.m_RightStick[0], gamepad.m_RightStick[1]);
            if (gamepad.m_LeftTrigger > 0.0)
                CC_LOG_DEBUG("Gamepad left trigger: {}", gamepad.m_LeftTrigger);
            if (gamepad.m_RightTrigger > 0.0)
                CC_LOG_DEBUG("Gamepad right trigger: {}", gamepad.m_RightTrigger);
        }
    };

    double previous = cc::current_time_steady_secs();

    while (!window.close_requested()) {
        double now = cc::current_time_steady_secs();

        window.poll_events(input);
        gamepad.poll(input.m_Gamepad, now);

        int num_steps = stepper.advance(now - previous);

        // simulation steps
        for (int i = 0; i < num_steps; ++i) {
            game_step(input);

            input.end_step();

            if (exit_after_steps.has_value()) {
                exit_after_steps.value()--;
                CC_LOG_DEBUG("Exiting after {} steps", exit_after_steps.value());

                if (exit_after_steps.value() <= 0)
                    return 0;
            }
        }

        // update the ui
        {
            imgui.new_frame(
                input,
                window.frame_input(),
                window.client_size(),
                now - previous
            );

            ImGui::Begin("Vespera");
            ImGui::Text("frame: %.2f ms", (now - previous) * 1000.0);
            ImGui::Text("steps this frame: %d", num_steps);
            ImGui::InputText("text", ui_text);
            if (ImGui::BeginChild("list", ImVec2(0, 150), ImGuiChildFlags_Borders))
                for (int i = 0; i < 100; ++i)
                    ImGui::Text("item %d", i);
            ImGui::EndChild();
            ImGui::End();

            ImGui::Render();
        }

        // render the frame
        vespera::render::RenderPacket packet;
        packet.m_Overlay = ImGui::GetDrawData();

        if (!renderer.render_frame(window.client_size(), packet))
            cc::this_thread_sleep_secs(0.010); // minimized

        previous = now;
    }

    return 0;
}
