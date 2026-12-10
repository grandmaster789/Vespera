#ifndef VESPERA_UI_IMGUI_PLATFORM_H
#define VESPERA_UI_IMGUI_PLATFORM_H

#include <typed-geometry/linalg/fwd.hh>
#include "input/keyboard.h"

namespace vespera::input    { struct InputState; }
namespace vespera::platform { struct FrameInput; }

namespace vespera::ui {
    class ImGuiPlatform {
    public:
        ImGuiPlatform();
        ~ImGuiPlatform();

        ImGuiPlatform             (const ImGuiPlatform&) = delete;
        ImGuiPlatform& operator = (const ImGuiPlatform&) = delete;

        // send input events, text input, and call ImGui::NewFrame()
        void new_frame(
            const input::InputState&    input_state,
            const platform::FrameInput& frame_input,
            tg::vec2i                   display_size,
            double                      delta_secs
        );

        [[nodiscard]] bool wants_mouse() const;    // when imgui claims the mouse, the game should ignore it
        [[nodiscard]] bool wants_keyboard() const; // when imgui claims the keyboard (textfields etc), the game should ignore it

    private:
        bool m_SentKeys[static_cast<int>(input::e_Key::count)] = {};
        bool m_SentButtons[3]                                  = {}; // left, right, middle mouse buttons
        bool m_SentMods[4]                                     = {}; // ctrl, shift, alt, super
    };
}

#endif
