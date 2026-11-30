#include "../platform.h"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_WINDOWS

#include "platform_windows.h"
#include "platform/platform_error.h"
#include "input/input.h"
#include "input_keyboard_win32.h"
#include "../window.h"

#include <clean-core/error/result.hh>
#include <clean-core/string/conversion.hh>
#include <typed-geometry/linalg/vec.hh>

namespace vespera::platform {
    struct Window::Impl {
        ~Impl() {
            if (m_Handle) {
                SetWindowLongPtrW(m_Handle, GWLP_USERDATA, 0); // clear the window's user data
                DestroyWindow(m_Handle);
            }
        }

        LRESULT handle(
            UINT   msg,
            WPARAM wparam,
            LPARAM lparam
        ) {
            using input::e_MouseButton;

            switch (msg) {
            case WM_CLOSE: {
                m_CloseRequested = true;
                return 0;
            }

            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                on_key(wparam, lparam, true); // update input keystate

                // let DefWindowProcW handle alt+F4, other keys are handled by us
                if (msg == WM_SYSKEYDOWN && wparam != VK_F4)
                    return 0;

                break;

            case WM_KEYUP:
            case WM_SYSKEYUP:
                on_key(wparam, lparam, false);
                return 0;

            case WM_MOUSEMOVE: {
                int32_t x = GET_X_LPARAM(lparam);
                int32_t y = GET_Y_LPARAM(lparam);

                if (m_InputState) {
                    auto old_position = m_InputState->m_Mouse.m_Position;
                    m_InputState->m_Mouse.m_Position = tg::pos2i { x, y };

                    if (!m_HasPosition)
                        m_HasPosition = true;
                    else
                        m_InputState->m_Mouse.m_Delta += m_InputState->m_Mouse.m_Position - old_position;
                }
                return 0;
            }

            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_RBUTTONDOWN:
            case WM_RBUTTONUP:
            case WM_MBUTTONDOWN:
            case WM_MBUTTONUP:
                return on_mouse_button(msg);

            case WM_MOUSEWHEEL: {
                if (m_InputState) {
                    float delta =
                        static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) /
                        static_cast<float>(WHEEL_DELTA);

                    m_InputState->m_Mouse.m_WheelDelta += delta;
                }
                return 0;
            }

            case WM_KILLFOCUS:
                if (m_InputState)
                    m_InputState->release_all();

                m_HasPosition = false;

                return 0;

            default:
                break;
            }

            return DefWindowProcW(m_Handle, msg, wparam, lparam);
        }

        void poll_events() {
            MSG msg;

            // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-peekmessagew
            while (PeekMessageW(
                &msg,      // lpMsg
                nullptr,   // hWnd
                0,         // wMsgFilterMin
                0,         // wMsgFilterMax
                PM_REMOVE  // wRemoveMsg
            )) {
                // NOTE TranslateMessage is only needed when we're handling WM_CHAR for text input
                //TranslateMessage(&msg); // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-translatemessage
                DispatchMessageW(&msg); // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-dispatchmessagew
            }
        }

        void on_key(WPARAM, LPARAM lp, bool is_down) {
            if (!m_InputState)
                return;

            auto key = input::key_from_win32_scancode(
                (lp >> 16) & 0xFF,
                !!((lp >> 24) & 1)
            );

            if (key.has_value()) {
                if (is_down)
                    m_InputState->m_Keyboard[key.value()].press();
                else
                    m_InputState->m_Keyboard[key.value()].release();
            }
        }

        LRESULT on_mouse_button(UINT msg) {
            using input::e_MouseButton;

            if (m_InputState) {
                e_MouseButton btn = e_MouseButton::count;
                bool pressed = true;

                switch (msg) {
                case WM_LBUTTONDOWN: btn = e_MouseButton::left;   break;
                case WM_RBUTTONDOWN: btn = e_MouseButton::right;  break;
                case WM_MBUTTONDOWN: btn = e_MouseButton::middle; break;

                case WM_LBUTTONUP: btn = e_MouseButton::left;   pressed = false; break;
                case WM_RBUTTONUP: btn = e_MouseButton::right;  pressed = false; break;
                case WM_MBUTTONUP: btn = e_MouseButton::middle; pressed = false; break;

                default:
                    break;
                }

                if (btn != e_MouseButton::count) {
                    if (pressed) {
                        m_InputState->m_Mouse[btn].press();
                        SetCapture(m_Handle);
                    }
                    else {
                        m_InputState->m_Mouse[btn].release();

                        // if no buttons are held, release the capture
                        if (m_InputState->m_Mouse.all_buttons_are_released())
                            ReleaseCapture();
                    }
                }
            }

            return 0;
        }

        static LRESULT CALLBACK wnd_proc(
            HWND   hwnd,
            UINT   msg,
            WPARAM wparam,
            LPARAM lparam
        ) {
            // https://learn.microsoft.com/en-us/windows/win32/winmsg/wm-nccreate
            if (msg == WM_NCCREATE) {
                // associate the window handle with a specific Impl object instance
                // (the pointer was passed in the CREATESTRUCTW structure)
                const auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(lparam);
                auto* self                = static_cast<Impl*>(create_struct->lpCreateParams);

                SetWindowLongPtrW(
                    hwnd,
                    GWLP_USERDATA,
                    reinterpret_cast<LONG_PTR>(self)
                );

                self->m_Handle = hwnd;
            }

            // attempt to extract the object pointer from the window handle
            // and pass the message to the appropriate object
            if (auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA)))
                return self->handle(msg, wparam, lparam);

            return DefWindowProcW(hwnd, msg, wparam, lparam);
        }

        HWND               m_Handle         = nullptr;
        bool               m_CloseRequested = false;
        bool               m_HasPosition    = false; // flag that skips the first mouse move event
        input::InputState* m_InputState     = nullptr;
    };

    cc::result<Window> Window::create(const WindowDesc& desc) {
        HMODULE instance = GetModuleHandleW(nullptr);

        static constexpr wchar_t k_window_class_name[] = L"Vespera Window Class";

        static bool is_registered = false;
        if (!is_registered) {
            // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setprocessdpiawarenesscontext
            SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // enable DPI awareness

            // https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-wndclassexa
            WNDCLASSEXW wc = {};
            wc.cbSize = sizeof(wc);
            wc.style  =
                CS_HREDRAW | // Redraws the entire window if a movement or size adjustment changes the width of the client area.
                CS_VREDRAW | // Redraws the entire window if a movement or size adjustment changes the height of the client area.
                CS_OWNDC;    // Allocates a unique device context for each window in the class
            wc.lpfnWndProc   = &Impl::wnd_proc;
            wc.hInstance     = instance;
            wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
            wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
            wc.lpszClassName = k_window_class_name;

            if (RegisterClassExW(&wc) == 0)
                return cc::error(last_os_error_message());

            is_registered = true;
        }

        // https://learn.microsoft.com/en-us/windows/win32/winmsg/window-styles
        // NOTE this is temporary until the plan has been verified to work
        DWORD style = WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX); // this disables resize controls

        RECT rect {
            .left   = 0,
            .top    = 0,
            .right  = static_cast<LONG>(desc.m_Width),
            .bottom = static_cast<LONG>(desc.m_Height)
        };

        // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-adjustwindowrectexfordpi
        AdjustWindowRectExForDpi(
            &rect,            // lpRect
            style,            // dwStyle
            FALSE,            // bMenu
            0,                // dwExStyle
            GetDpiForSystem() // initially start with systemwide DPI
        );

        auto result = cc::make_unique<Impl>();

        // convert the title to utf-16
        static_assert(sizeof(wchar_t) == sizeof(char16_t), "Expecting wide characters to be equivalent to utf16");
        auto wide_title = cc::utf8_to_utf16(desc.m_Title);
        wide_title.push_back(u'\0'); // manual null-termination

        // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-createwindowexa
        auto hwnd = CreateWindowExW(
            0,                                            // dwExStyle
            k_window_class_name,                          // lpClassName
            reinterpret_cast<LPCWSTR>(wide_title.data()), // lpWindowName
            style,                                        // dwStyle
            0,                                            // X (top left corner)
            0,                                            // Y (top left corner)
            rect.right - rect.left,                       // nWidth
            rect.bottom - rect.top,                       // nHeight
            nullptr,                                      // hWndParent
            nullptr,                                      // hMenu
            instance,                                     // hInstance
            result.get()                                  // lpParam
        );

        if (!hwnd)
            return cc::error(last_os_error_message());

        // see if the initial guess was correct
        auto actual_dpi = GetDpiForWindow(hwnd);
        if (actual_dpi != GetDpiForSystem()) {
            rect = {
                .left   = 0,
                .top    = 0,
                .right  = static_cast<LONG>(desc.m_Width),
                .bottom = static_cast<LONG>(desc.m_Height)
            };

            AdjustWindowRectExForDpi(
                &rect,
                style,
                false,
                0,
                actual_dpi
            );

            // https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowpos
            SetWindowPos(
                hwnd,
                nullptr,
                0,
                0,
                rect.right - rect.left,
                rect.bottom - rect.top,
                SWP_NOZORDER |
                SWP_NOMOVE |
                SWP_NOACTIVATE
            );
        }

        ShowWindow(result->m_Handle, SW_SHOW);

        return Window(std::move(result));
    }

    Window::Window(cc::unique_ptr<Impl>&& impl):
        m_Impl(std::move(impl))
    {
    }

    Window::~Window() = default;
    Window::Window(Window&&) noexcept = default;
    Window& Window::operator = (Window&&) noexcept = default;

    void Window::poll_events(input::InputState& is) {
        m_Impl->m_InputState = &is;
        m_Impl->poll_events();
        m_Impl->m_InputState = nullptr;
    }

    void Window::close() {
        m_Impl->m_CloseRequested = true;
    }

    bool Window::close_requested() const {
        return m_Impl->m_CloseRequested;
    }

    tg::vec2i Window::client_size() const {
        RECT rect = {};
        GetClientRect(m_Impl->m_Handle, &rect);

        return tg::vec2i {
            rect.right - rect.left,
            rect.bottom - rect.top
        };
    }

    NativeWindow Window::native() const {
        NativeWindow result = {};
        result.m_Discriminator = NativeWindow::e_Discriminator::windows;
        result.m_Hwnd = m_Impl->m_Handle;
        return result;
    }
}

#endif
