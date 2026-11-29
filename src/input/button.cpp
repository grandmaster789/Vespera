#include "button.h"

namespace vespera::input {
    void ButtonState::press() {
        if (!m_Down) {
            m_Down    = true;
            m_Pressed = true;

            if (m_OnPress)
                m_OnPress();
        }
    }

    void ButtonState::release() {
        if (m_Down) {
            m_Down     = false;
            m_Released = true;

            if (m_OnRelease)
                m_OnRelease();
        }
    }

    void ButtonState::clear_edges() {
        m_Pressed  = false;
        m_Released = false;
    }

    void ButtonState::set_press_callback(const std::function<void()>& callback) {
        m_OnPress = callback;
    }

    void ButtonState::set_release_callback(const std::function<void()>& callback) {
        m_OnRelease = callback;
    }
}
