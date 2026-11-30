#include "mouse.h"

namespace vespera::input {
    void MouseState::clear_deltas() {
        m_Delta      = tg::vec2i::zero;
        m_WheelDelta = 0.0f;
    }

    void MouseState::clear_edges() {
        for (auto& b: m_ButtonStates)
            b.clear_edges();
    }

    void MouseState::release_all() {
        for (auto& b: m_ButtonStates)
            b.release();
    }

    bool MouseState::all_buttons_are_released() const {
        bool result = true;

        for (auto& b: m_ButtonStates)
            result &= !b.m_Down;

        return result;
    }

    ButtonState& MouseState::operator[](e_MouseButton button) {
        using MT = std::underlying_type_t<e_MouseButton>;

        return m_ButtonStates[static_cast<MT>(button)];
    }

    const ButtonState& MouseState::operator[](e_MouseButton button) const {
        using MT = std::underlying_type_t<e_MouseButton>;

        return m_ButtonStates[static_cast<MT>(button)];
    }

    void MouseState::for_all_buttons(MouseButtonCallback callback) const {
        using MT = std::underlying_type_t<e_MouseButton>;

        for (MT i = 0;
            i < static_cast<MT>(e_MouseButton::count);
            ++i
        )
            callback(
                static_cast<e_MouseButton>(i),
                m_ButtonStates[i]
            );
    }
}

void cc::custom::formatter<vespera::input::e_MouseButton>::format(
    format_sink                   out,
    string_view                   /*spec*/,
    vespera::input::e_MouseButton button
) {
    using vespera::input::e_MouseButton;

    switch (button) {
    case e_MouseButton::left:   out.put("<Left mouse button>");   break;
    case e_MouseButton::right:  out.put("<Right mouse button>");  break;
    case e_MouseButton::middle: out.put("<Middle mouse button>"); break;
    case e_MouseButton::count:  out.put("<Mouse button count>");  break;
    }
}