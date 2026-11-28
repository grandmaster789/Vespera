#include <charconv>
#include <string_view>
#include <optional>

#include "core/engine.h"
#include "platform/window.h"
#include "clean-core/record/log.hh"
#include "input/input.h"

int main(int argc, char* argv[]) {
    using vespera::core::Engine;
    using vespera::platform::WindowDesc;
    using vespera::platform::Window;
    using vespera::input::InputState;

    Engine engine;

    std::optional<int> exit_after_steps;

    CC_LOG_INFO("Vespera {}", VESPERA_VERSION);

    for (int i = 0; i < argc; ++i) {
        // positional interpretation of --exit-after-steps
        if (argv[i] == std::string_view("--exit-after-steps")) {
            if (i + 1 >= argc) {
                CC_LOG_ERROR("Missing argument for --exit-after-steps");
                return 2;
            }

            std::string_view str{argv[i + 1]};
            int result{};

            auto [ptr, ec] = std::from_chars(
                str.data(),
                str.data() + str.size(),
                result
            );

            if (ptr != str.data() + str.size()) {
                CC_LOG_ERROR("Failed to parse --exit-after-steps: {}", str);
                return 2;
            }

            if (ec == std::errc{}) {
                exit_after_steps = result;

                if (exit_after_steps < 0)
                    CC_LOG_WARNING("Negative value for --exit-after-steps: {}", result);
            }
            else {
                CC_LOG_ERROR("Failed to parse --exit-after-steps: {}", str);
                return 2;
            }
        }
    }

    WindowDesc desc;
    auto window = Window::create(desc);

    if (!window) {
        CC_LOG_ERROR("Failed to create window: {}", window.error());
        return 1;
    }

    auto client_size = window->client_size();

    CC_LOG_INFO("Window created: {}x{}", client_size[0], client_size[1]);

    InputState input;

    while (
        !window->close_requested() &&
        (!exit_after_steps || (*exit_after_steps)-- > 0)
    ) {
        window->poll_events(input);

        input.end_step();
    }

    return 0;
}
