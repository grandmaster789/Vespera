#include "platform/platform.h"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_WINDOWS

#include "input/gamepad.h"
#include "platform/gamepad.h"
#include "platform/windows/platform_windows.h"

#include <clean-core/record/log.hh>
#include <clean-core/error/optional.hh>

namespace vespera::platform {
    struct Gamepad::Impl {
        void poll(
            GamepadState& state,
            double        now_secs
        ) {
            if (!m_Slot.has_value()) {
                // poll for a gamepad, at most once a second
                if (now_secs - m_LastAttempt >= 1.0) {
                    m_LastAttempt = now_secs;

                    for (int i = 0; i < 4; ++i) {
                        // https://learn.microsoft.com/en-us/windows/win32/api/xinput/nf-xinput-xinputgetstate
                        // NOTE m_State may contain garbage if the call fails;
                        //      it doesn't matter because we only use it if the call succeeds
                        if (XInputGetState(i, &m_State) == ERROR_SUCCESS) {
                            CC_LOG_INFO("Connected gamepad at slot {}", i);
                            m_Slot  = i;
                            state.connect();
                            break;
                        }
                    }
                }
            }

            if (m_Slot.has_value()) {
                if (XInputGetState(m_Slot.value(), &m_State) != ERROR_SUCCESS) {
                    CC_LOG_INFO("Disconnected gamepad at slot {}", m_Slot.value());
                    state.disconnect();
                    m_Slot = {};
                    return;
                }

                // https://learn.microsoft.com/en-us/windows/win32/api/xinput/ns-xinput-xinput_gamepad
                state.m_LeftTrigger  = input::GamepadState::normalize_trigger(m_State.Gamepad.bLeftTrigger, 0, 255);
                state.m_RightTrigger = input::GamepadState::normalize_trigger(m_State.Gamepad.bRightTrigger, 0, 255);
                state.m_LeftStick    = input::GamepadState::apply_radial_deadzone(
                    tg::vec2f{
                        input::GamepadState::normalize_axis(m_State.Gamepad.sThumbLX, -32'768, 32'767),
                        input::GamepadState::normalize_axis(m_State.Gamepad.sThumbLY, -32'768, 32'767)
                    },
                    input::GamepadState::k_LeftStickDeadzone
                );
                state.m_RightStick    = input::GamepadState::apply_radial_deadzone(
                    tg::vec2f{
                        input::GamepadState::normalize_axis(m_State.Gamepad.sThumbRX, -32'768, 32'767),
                        input::GamepadState::normalize_axis(m_State.Gamepad.sThumbRY, -32'768, 32'767)
                    },
                    input::GamepadState::k_RightStickDeadzone
                );

                using input::e_GamepadButton;

                auto update_button = [&](e_GamepadButton button, bool pressed) {
                    if (pressed)
                        state[button].press();
                    else
                        state[button].release();
                };

                update_button(e_GamepadButton::a, m_State.Gamepad.wButtons & XINPUT_GAMEPAD_A);
                update_button(e_GamepadButton::b, m_State.Gamepad.wButtons & XINPUT_GAMEPAD_B);
                update_button(e_GamepadButton::x, m_State.Gamepad.wButtons & XINPUT_GAMEPAD_X);
                update_button(e_GamepadButton::y, m_State.Gamepad.wButtons & XINPUT_GAMEPAD_Y);

                update_button(e_GamepadButton::left_shoulder,  m_State.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER);
                update_button(e_GamepadButton::right_shoulder, m_State.Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER);
                update_button(e_GamepadButton::back,           m_State.Gamepad.wButtons & XINPUT_GAMEPAD_BACK);
                update_button(e_GamepadButton::start,          m_State.Gamepad.wButtons & XINPUT_GAMEPAD_START);

                update_button(e_GamepadButton::left_thumb,  m_State.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB);
                update_button(e_GamepadButton::right_thumb, m_State.Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB);

                update_button(e_GamepadButton::dpad_up,    m_State.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_UP);
                update_button(e_GamepadButton::dpad_down,  m_State.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN);
                update_button(e_GamepadButton::dpad_left,  m_State.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT);
                update_button(e_GamepadButton::dpad_right, m_State.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT);
            }
        }

        double            m_LastAttempt = -1.0; // set this to -1.0 so that we immediately poll on the first call
        XINPUT_STATE      m_State = {};         // https://learn.microsoft.com/en-us/windows/win32/api/xinput/ns-xinput-xinput_state
        cc::optional<int> m_Slot;
    };

    Gamepad::Gamepad() {
        m_Impl = cc::make_unique<Impl>();
    }

    Gamepad::~Gamepad() = default;

    void Gamepad::poll(
        GamepadState& state,
        double        now_secs
    ) {
        m_Impl->poll(state, now_secs);
    }
}

#endif
