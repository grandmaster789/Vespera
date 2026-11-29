#ifndef VESPERA_INPUT_BUTTON_H
#define VESPERA_INPUT_BUTTON_H

#include <functional>

namespace vespera::input {
    /*
     * We don't compare button states between two frames, but use a latching approach instead
     * - a tap that goes up and down in a single frame should remain 'pressed'
     * - with several simulation steps in one frame, only the first step sees the transition
     */
    struct ButtonState {
        void press();       // ignored while already pressed (key repeat)
        void release();     // ignored while already up
        void clear_edges(); // edges means pressed/released flags

        void set_press_callback  (const std::function<void()>& callback);
        void set_release_callback(const std::function<void()>& callback);

        // NOTE may revisit this in the future, possibly if we're replaying inputs we may want to pack this
        bool m_Down     = false;
        bool m_Pressed  = false;
        bool m_Released = false;

        // NOTE this is not great, but it's simple and works for now
        std::function<void()> m_OnPress;
        std::function<void()> m_OnRelease;
    };
}

#endif