#include <charconv>
#include <string_view>
#include <optional>
#include <format>
#include <expected>

#include "core/engine.h"
#include "core/fixed_step.h"
#include "platform/window.h"
#include "platform/gamepad.h"
#include "input/input.h"

#include "clean-core/record/log.hh"
#include "clean-core/record/domain.hh"
#include "clean-core/thread/thread.hh"
#include "clean-core/common/time.hh"

std::expected<std::optional<int>, std::string> parse_arg_exit_after_steps(
    int argc,
    char* argv[],
    int i
) {
    // positional interpretation of --exit-after-steps
    if (argv[i] == std::string_view("--exit-after-steps")) {
        if (i + 1 >= argc)
            return std::unexpected("Missing argument for --exit-after-steps");

        // parse the positional argument directly after the flag
        std::string_view str{argv[i + 1]};
        int result{};

        auto [ptr, ec] = std::from_chars(
            str.data(),
            str.data() + str.size(),
            result
        );

        if (
            ec != std::errc{} ||           // verify that parsing was successful
            ptr != str.data() + str.size() // verify that the entire string was parsed
        )
            return std::unexpected(std::format("Failed to parse --exit-after-steps: {}", str));

        if (result < 0)
            CC_LOG_WARNING("Negative value for --exit-after-steps: {}", result);

        return result;
    }

    return std::nullopt;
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

    Engine engine;

    cc::rec::g_default_domain.set_enabled(cc::rec::level::debug, true); // enable debug logging for the default domain

    std::optional<int> exit_after_steps;

    CC_LOG_INFO("Vespera {}", VESPERA_VERSION);

    // NOTE not super clean, but this will work while we only have a single
    //      commandline flag with a positional argument directly after it
    for (int i = 0; i < argc; ++i) {
        if (!exit_after_steps) {
            auto parse_result = parse_arg_exit_after_steps(argc, argv, i);

            if (!parse_result.has_value()) {
                CC_LOG_ERROR("{}", parse_result.error());
                return 2;
            }

            exit_after_steps = parse_result.value();
        }
    }

    constexpr double k_sim_step_secs = 1.0 / 120.0; // aim for 120 fps (placeholder)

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

    auto game_step = [&window](const InputState& input) {
        if (input.m_Keyboard[e_Key::escape].m_Pressed)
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

    // this is temporary - in milestone 2 we'll pace the loop using vsync instead
    cc::scoped_scheduler_tick ticker; // makes the os scheduler tick at a finer resolution

    while (!window.close_requested()) {
        double now = cc::current_time_steady_secs();

        window.poll_events(input);
        gamepad.poll(input.m_Gamepad, now);

        int num_steps = stepper.advance(now - previous);

        for (int i = 0; i < num_steps; ++i) {
            if (exit_after_steps) {
                (*exit_after_steps)--;
                CC_LOG_DEBUG("Exiting after {} steps", *exit_after_steps);

                if (*exit_after_steps <= 0)
                    return 0;
            }

            game_step(input);

            input.end_step();
        }

        previous = now;
        cc::this_thread_sleep_secs(k_sim_step_secs * (1.0 - stepper.alpha()));
    }

    return 0;
}
