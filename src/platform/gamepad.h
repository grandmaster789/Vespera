#ifndef VESPERA_PLATFORM_GAMEPAD_H
#define VESPERA_PLATFORM_GAMEPAD_H

#include <clean-core/memory/unique_ptr.hh>

namespace vespera::input {
    struct GamepadState;
}

namespace vespera::platform {
    class Gamepad {
    public:
        using GamepadState = input::GamepadState;

        Gamepad();
        ~Gamepad();

        Gamepad(const Gamepad&) = delete;
        Gamepad& operator=(const Gamepad&) = delete;

        // reads the first connected gamepad into state
        // while none are connected, looks for at most 1 second
        // (now_secs comes from steady clock)
        // Logs connect and disconnect events, once each
        void poll(GamepadState& state, double now_secs);

    private:
        struct Impl;
        cc::unique_ptr<Impl> m_Impl;
    };
}

#endif
