#include <charconv>
#include <string_view>
#include <optional>
#include <format>
#include <expected>

#include "core/engine.h"
#include "platform/window.h"
#include "platform/gamepad.h"
#include "clean-core/record/log.hh"
#include "clean-core/record/domain.hh"
#include "clean-core/thread/thread.hh"
#include "core/fixed_step.h"
#include "input/input.h"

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
    using vespera::input::e_Key;

    Engine engine;

    cc::rec::g_default_domain.set_enabled(cc::rec::level::debug, true); // enable debug logging for the default domain

    std::optional<int> exit_after_steps;

    CC_LOG_INFO("Vespera {}", VESPERA_VERSION);

    // NOTE not super clean, but this will work while we only have a single
    //      commandline flag with a positional argument directly after it
    for (int i = 0; i < argc; ++i) {
        auto parse_result = parse_arg_exit_after_steps(argc, argv, i);

        if (!parse_result.has_value()) {
            CC_LOG_ERROR("{}", parse_result.error());
            return 2;
        }

        exit_after_steps = parse_result.value();
    }

    constexpr double k_sim_step_secs = 1.0 / 120.0; // aim for 120 fps (placeholder)

    WindowDesc desc;
    auto window = Window::create(desc);
    InputState input;
    Gamepad    gamepad;
    FixedStep  stepper(k_sim_step_secs);

    if (!window) {
        CC_LOG_ERROR("Failed to create window: {}", window.error());
        return 1;
    }

    auto client_size = window->client_size();
    CC_LOG_INFO("Window created: {}x{}", client_size[0], client_size[1]);

    input.m_Keyboard.set_press_callback  ([](e_Key k) { CC_LOG_DEBUG("Key pressed: {}", k); });
    input.m_Keyboard.set_release_callback([](e_Key k) { CC_LOG_DEBUG("Key released: {}", k); });

    auto game_step = [&window](const InputState& input) {
        if (input.m_Keyboard[e_Key::escape].m_Pressed)
            window->close();
    };

    double start_time = cc::current_time_steady_secs();

    while (
        !window->close_requested() &&
        (!exit_after_steps || (*exit_after_steps)-- > 0)
    ) {
        double now = cc::current_time_steady_secs() - start_time;

        window->poll_events(input);
        gamepad.poll(input.m_Gamepad, now);

        int num_steps = stepper.advance(now);

        for (int i = 0; i < num_steps; ++i) {
            game_step(input);

            cc::this_thread_sleep_secs(k_sim_step_secs * (1.0 - stepper.alpha()));
        }

        input.end_step();
    }

    return 0;
}
