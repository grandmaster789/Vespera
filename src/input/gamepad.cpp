#include "gamepad.h"

namespace vespera::input {
    void GamepadState::connect() {
        m_Connected = true; // placeholder
    }

    void GamepadState::disconnect() {
        m_Connected = false; // placeholder
        reset();
    }

    void GamepadState::clear_edges() {
        for (auto& b: m_Buttons)
            b.clear_edges();
    }

    void GamepadState::reset() {
        // release all buttons
        for (auto& b: m_Buttons)
            b.release();

        // zero both axes
        m_LeftStick  = tg::vec2f::zero;
        m_RightStick = tg::vec2f::zero;

        // zero the triggers
        m_LeftTrigger  = 0.0f;
        m_RightTrigger = 0.0f;
    }

    ButtonState& GamepadState::operator[](e_GamepadButton b) {
        using GT = std::underlying_type_t<e_GamepadButton>;

        return m_Buttons[static_cast<GT>(b)];
    }

    const ButtonState& GamepadState::operator[](e_GamepadButton b) const {
        using GT = std::underlying_type_t<e_GamepadButton>;

        return m_Buttons[static_cast<GT>(b)];
    }

    float GamepadState::normalize_axis(
            int32_t value,
            int32_t minimum,
            int32_t maximum
    ) {
        CC_ASSERT_ALWAYS(minimum <= maximum, "Minimum must be lower than maximum");

        if (value <= minimum)
            return -1.0f;

        if (value >= maximum)
            return 1.0f;

        // calculate in [0..1] range
        auto result = static_cast<float>(value - minimum) / static_cast<float>(maximum - minimum);

        // rescale to [-1..1]
        return 2.0f * result - 1.0f;
    }

    float GamepadState::normalize_trigger(
        int32_t value,
        int32_t minimum,
        int32_t maximum
    ) {
        CC_ASSERT_ALWAYS(minimum <= maximum, "Minimum must be lower than maximum");

        if (value <= minimum)
            return 0.0f;
        if (value >= maximum)
            return 1.0f;

        // directly determine the result in [0..1]
        return static_cast<float>(value - minimum) / (static_cast<float>(maximum - minimum));
    }

    tg::vec2f GamepadState::apply_radial_deadzone(
        tg::vec2f stick,
        float     deadzone
    ) {
        auto len = stick.length();

        // inside deadzone, return zero
        // outside deadzone, rescale from the non-deadzone area
        if (len <= deadzone)
            return tg::vec2f::zero;

        // the area around the deadzone should smoothly transition from 0 to 1
        float minimum = len;
        if (minimum < 1.0f)
            minimum = 1.0f;

        auto new_len = (minimum - deadzone) / (1.0f - deadzone);

        return (stick / len) * new_len;
    }

    void GamepadState::for_all_buttons(ButtonCallback callback) const {
        using UT = std::underlying_type_t<e_GamepadButton>;

        for (UT i = 0;
            i < static_cast<UT>(e_GamepadButton::count);
            ++i
        ) {
            callback(static_cast<e_GamepadButton>(i), m_Buttons[i]);
        }
    }
}

void cc::custom::formatter<vespera::input::e_GamepadButton>::format(
    format_sink                     out,
    string_view                     /*spec*/,
    vespera::input::e_GamepadButton button
) {
    using vespera::input::e_GamepadButton;

    switch (button) {
        case e_GamepadButton::a: out.put("<Gamepad A>"); break;
        case e_GamepadButton::b: out.put("<Gamepad B>"); break;
        case e_GamepadButton::x: out.put("<Gamepad X>"); break;
        case e_GamepadButton::y: out.put("<Gamepad Y>"); break;

        case e_GamepadButton::left_shoulder:  out.put("<Gamepad Left Shoulder>");    break;
        case e_GamepadButton::right_shoulder: out.put("<Gamepad Right Shoulder>");   break;
        case e_GamepadButton::back:           out.put("<Gamepad Back>");             break;
        case e_GamepadButton::start:          out.put("<Gamepad Start>");            break;
        case e_GamepadButton::left_thumb:     out.put("<Gamepad Left Thumbstick>");  break;
        case e_GamepadButton::right_thumb:    out.put("<Gamepad Right Thumbstick>"); break;

        case e_GamepadButton::dpad_up:    out.put("<Gamepad dpad up>");    break;
        case e_GamepadButton::dpad_down:  out.put("<Gamepad dpad down>");  break;
        case e_GamepadButton::dpad_left:  out.put("<Gamepad dpad left>");  break;
        case e_GamepadButton::dpad_right: out.put("<Gamepad dpad right>"); break;

        case e_GamepadButton::count:  out.put("<Gamepad button count>");  break;
    }
}