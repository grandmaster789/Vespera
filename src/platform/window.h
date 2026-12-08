#ifndef VESPERA_PLATFORM_WINDOW_H
#define VESPERA_PLATFORM_WINDOW_H

#include <cstdint>
#include <vector>

#include <typed-geometry/linalg/fwd.hh>
#include <clean-core/string/string.hh>
#include <clean-core/memory/unique_ptr.hh>
#include <clean-core/error/result.hh>


namespace vespera::input {
    struct InputState;
}

namespace vespera::platform {
    struct WindowDesc {
        cc::string m_Title  = "Vespera";
        int        m_Width  = 1280;
        int        m_Height = 720;
    };

    struct FrameInput {
        std::vector<char32_t> m_Text;      // characters typed during last poll_events
        float                 m_Wheel = 0; // wheel notches during last poll_events
    };

    struct NativeWindow {
        enum class e_Discriminator:
            unsigned char
        {
            unknown,
            windows,
            linux_xcb
        } m_Discriminator = e_Discriminator::unknown;

        void*    m_Hwnd          = nullptr; // Windows only HWND
        void*    m_XcbConnection = nullptr; // Linux only
        uint32_t m_XcbWindow     = 0;       // only used on Linux
    };

    class Window {
    public:
        static cc::result<Window> create(const WindowDesc& desc);
        ~Window();

        Window             (Window&&) noexcept;
        Window& operator = (Window&&) noexcept;
        Window             (const Window&) = delete;
        Window& operator = (const Window&) = delete;

                      void              poll_events(input::InputState& is); // drains the OS queue without blocking
                      void              close();
        [[nodiscard]] bool              close_requested() const;
        [[nodiscard]] const FrameInput& frame_input() const;
        [[nodiscard]] tg::vec2i         client_size() const;
        [[nodiscard]] NativeWindow      native() const;

    private:
        struct Impl;
        explicit Window(cc::unique_ptr<Impl>&& impl);
        cc::unique_ptr<Impl> m_Impl;
    };
}

#endif
