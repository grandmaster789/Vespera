#include "actions.h"

namespace vespera::input {
    Actions ActionMapper::map(
        const InputState& is,
        CaptureState      cap
    ) {
        const auto& keyboard = is.m_Keyboard;
        const auto& mouse    = is.m_Mouse;
        const auto& gamepad  = is.m_Gamepad;

        // when the gamepad is disconnected, it doesn't contribute
        const tg::vec2f left_stick  = gamepad.m_Connected ? gamepad.m_LeftStick  : tg::vec2f::zero;
        const tg::vec2f right_stick = gamepad.m_Connected ? gamepad.m_RightStick : tg::vec2f::zero;
        const bool      mouse_free  = !cap.m_Mouse;

        Actions result;

        // movement comes from WASD and left stick, clamped to length 1
        tg::vec2f movement = left_stick;

        if (!cap.m_Keyboard) {
            if (keyboard[e_Key::d].m_Down) movement[0] += 1.0f;
            if (keyboard[e_Key::a].m_Down) movement[0] -= 1.0f;
            if (keyboard[e_Key::w].m_Down) movement[1] += 1.0f;
            if (keyboard[e_Key::s].m_Down) movement[1] -= 1.0f;
        }

        if (movement.length_sqr() > 1.0f)
            movement = movement.normalized();

        result.m_Move = movement;

        // aim comes from the last aim source
        if (mouse_free && (
            mouse.m_Delta != tg::vec2i::zero ||
            mouse[e_MouseButton::left].m_Pressed
        ))
            m_LastAim = e_AimSource::cursor;

        if (right_stick != tg::vec2f::zero)
            m_LastAim = e_AimSource::stick;

        result.m_AimSource = m_LastAim;
        result.m_AimStick  = right_stick;
        result.m_AimCursor = mouse.m_Position;

        // fire comes from either gamepad right stick or mouse click

        if (right_stick.length() > k_stick_fire_threshold)
            result.m_Fire = true;

        // m_Pressed: a click that went down and up between two polls still fires once
        if (mouse_free && (
            mouse[e_MouseButton::left].m_Down ||
            mouse[e_MouseButton::left].m_Pressed
        ))
            result.m_Fire = true;

        return result;
    }
}

void cc::custom::formatter<vespera::input::e_AimSource>::format(
    format_sink                 out,
    string_view                 /*spec*/,
    vespera::input::e_AimSource aim
) {
    using vespera::input::e_AimSource;

    switch (aim) {
        case e_AimSource::none:   out.put("<Aim: none>");   break;
        case e_AimSource::cursor: out.put("<Aim: cursor>"); break;
        case e_AimSource::stick:  out.put("<Aim: stick>");  break;
    }
}