#include "core/engine.h"
#include "platform/window.h"
#include "clean-core/record/log.hh"
#include "input/input.h"

int main() {
    using vespera::core::Engine;
    using vespera::platform::WindowDesc;
    using vespera::platform::Window;
    using vespera::input::InputState;

    Engine engine;

    CC_LOG_INFO("Vespera {}", VESPERA_VERSION);

    WindowDesc desc;
    auto window = Window::create(desc);

    auto client_size = window->client_size();

    CC_LOG_INFO("Window created: {}x{}", client_size[0], client_size[1]);

    InputState input;

    while (!window->close_requested()) {
        window->poll_events(input);



        input.end_step();
    }

    return 0;
}
