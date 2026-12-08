#include "imgui_platform.h"
#include "input/input.h"
#include "platform/window.h"

#include <imgui/imgui.h>
#include <typed-geometry/linalg/vec.hh>

namespace {
    using vespera::input::e_Key;

    ImGuiKey to_imgui_key(e_Key k) {
        auto idx = static_cast<int>(k);

        constexpr int k_a = static_cast<int>(e_Key::a);
        constexpr int k_z = static_cast<int>(e_Key::z);
        constexpr int k_0 = static_cast<int>(e_Key::digit_0);
        constexpr int k_9 = static_cast<int>(e_Key::digit_9);
        constexpr int k_f1 = static_cast<int>(e_Key::f1);
        constexpr int k_f12 = static_cast<int>(e_Key::f12);

        // first cover several ranges
        if (idx >= k_a && idx <= k_z)
            return static_cast<ImGuiKey>(ImGuiKey_A + idx - k_a);
        if (idx >= k_0 && idx <= k_9)
            return static_cast<ImGuiKey>(ImGuiKey_0 + idx - k_0);
        if (idx >= k_f1 && idx <= k_f12)
            return static_cast<ImGuiKey>(ImGuiKey_F1 + idx - k_f1);

        // next cover individual mappings
        switch (k) {
            case e_Key::left_shift:  return ImGuiKey_LeftShift;
            case e_Key::right_shift: return ImGuiKey_RightShift;
            case e_Key::left_ctrl:   return ImGuiKey_LeftCtrl;
            case e_Key::right_ctrl:  return ImGuiKey_RightCtrl;
            case e_Key::left_alt:    return ImGuiKey_LeftAlt;
            case e_Key::right_alt:   return ImGuiKey_RightAlt;
            case e_Key::left_super:  return ImGuiKey_LeftSuper;
            case e_Key::right_super: return ImGuiKey_RightSuper;
            case e_Key::menu:        return ImGuiKey_Menu;

            case e_Key::up:          return ImGuiKey_UpArrow;
            case e_Key::down:        return ImGuiKey_DownArrow;
            case e_Key::right:       return ImGuiKey_RightArrow;
            case e_Key::left:        return ImGuiKey_LeftArrow;

            case e_Key::escape:      return ImGuiKey_Escape;
            case e_Key::space:       return ImGuiKey_Space;
            case e_Key::enter:       return ImGuiKey_Enter;
            case e_Key::tab:         return ImGuiKey_Tab;
            case e_Key::backspace:   return ImGuiKey_Backspace;

            case e_Key::home:        return ImGuiKey_Home;
            case e_Key::end:         return ImGuiKey_End;
            case e_Key::insert:      return ImGuiKey_Insert;
            case e_Key::del:         return ImGuiKey_Delete;
            case e_Key::page_up:     return ImGuiKey_PageUp;
            case e_Key::page_down:   return ImGuiKey_PageDown;

        default:
            return ImGuiKey_None;
        }
    }
}

namespace vespera::ui {
    ImGuiPlatform::ImGuiPlatform() {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();

        // indicate what sr::imgui_routine implements
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
        io.Fonts->TexDesiredFormat = ImTextureFormat_RGBA32; // shader samples .rgba
        io.IniFilename             = nullptr;                // we don't expect an imgui.ini in the working directory
        io.BackendPlatformName     = "vespera";
    }

    ImGuiPlatform::~ImGuiPlatform() {
        ImGui::DestroyContext();
    }

    void ImGuiPlatform::new_frame(
        const input::InputState&    input_state,
        const platform::FrameInput& frame_input,
        tg::vec2i                   display_size,
        double                      delta_secs
    ) {
        using input::e_Key;

        auto& io = ImGui::GetIO();

        io.DisplaySize = ImVec2(
            static_cast<float>(display_size[0]),
            static_cast<float>(display_size[1])
        );
        if (delta_secs > 0)
            io.DeltaTime = static_cast<float>(delta_secs);
        else
            io.DeltaTime = 1.0f / 60.0f;

        io.AddMousePosEvent(
            static_cast<float>(input_state.m_Mouse.m_Position[0]),
            static_cast<float>(input_state.m_Mouse.m_Position[1])
        );

        // e_MouseButton order matches ImGui's button indices
        for (int button = 0; button < 3; ++button) {
            bool is_down = input_state.m_Mouse[static_cast<input::e_MouseButton>(button)].m_Down;

            if (is_down != m_SentButtons[button]) {
                io.AddMouseButtonEvent(button, is_down);
                m_SentButtons[button] = is_down;
            }
        }

        if (frame_input.m_Wheel != 0.0f)
            io.AddMouseWheelEvent(0.0f, frame_input.m_Wheel);

        const auto& keys = input_state.m_Keyboard;
        const bool mods[4] = {
            keys[e_Key::left_ctrl].m_Down  || keys[e_Key::right_ctrl].m_Down,
            keys[e_Key::left_shift].m_Down || keys[e_Key::right_shift].m_Down,
            keys[e_Key::left_alt].m_Down   || keys[e_Key::right_alt].m_Down,
            keys[e_Key::left_super].m_Down || keys[e_Key::right_super].m_Down
        };
        const ImGuiKey mod_keys[4] = {
            ImGuiMod_Ctrl,
            ImGuiMod_Shift,
            ImGuiMod_Alt,
            ImGuiMod_Super
        };

        for (int i = 0; i < 4; ++i) {
            if (mods[i] != m_SentMods[i]) {
                io.AddKeyEvent(mod_keys[i], mods[i]);
                m_SentMods[i] = mods[i];
            }
        }

        for (int i = 0; i < static_cast<int>(e_Key::count); ++i) {
            const auto key     = static_cast<e_Key>(i);
            const bool is_down = keys[key].m_Down;

            if (is_down == m_SentKeys[i])
                continue;

            m_SentKeys[i] = is_down;

            if (const auto igk = to_imgui_key(key); igk != ImGuiKey_None)
                io.AddKeyEvent(igk, is_down);
        }

        for (const char32_t c: frame_input.m_Text)
            io.AddInputCharacter(static_cast<unsigned int>(c));

        ImGui::NewFrame();
    }

    bool ImGuiPlatform::wants_mouse() const {
        return ImGui::GetIO().WantCaptureMouse;
    }

    bool ImGuiPlatform::wants_keyboard() const {
        return ImGui::GetIO().WantCaptureKeyboard;
    }
}
