#include "../platform.h"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_LINUX

#include <xcb/xcb.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

#include "../window.h"
#include "input/input.h"
#include "input_keyboard_xcb.h"

#include <typed-geometry/linalg/vec.hh>
#include <clean-core/error/result.hh>
#include <clean-core/container/ringbuffer.hh>
#include <clean-core/string/string.hh>

namespace vespera::platform {
    namespace {
        cc::string connection_error_message(int error) {
            switch (error) {
            case XCB_CONN_ERROR:                   return "could not connect to the X display (check DISPLAY and X authorization)";
            case XCB_CONN_CLOSED_EXT_NOTSUPPORTED: return "the X connection was closed because an extension is not supported";
            case XCB_CONN_CLOSED_MEM_INSUFFICIENT: return "the X connection was closed because memory was insufficient";
            case XCB_CONN_CLOSED_REQ_LEN_EXCEED:   return "the X connection was closed because a request was too large";
            case XCB_CONN_CLOSED_PARSE_ERR:        return "the X connection was closed because the server response could not be parsed";
            case XCB_CONN_CLOSED_INVALID_SCREEN:   return "the X connection was closed because the selected screen is invalid";
            case XCB_CONN_CLOSED_FDPASSING_FAILED: return "the X connection was closed because file-descriptor passing failed";
            default:
                return "unknown X connection error " + cc::to_string(error);
            }
        }

        cc::string request_error_message(const xcb_generic_error_t* error) {
            return "XCB request failed with error code " + cc::to_string(error->error_code);
        }

        cc::result<xcb_atom_t> intern_atom(
            xcb_connection_t* connection,
            cc::string_view   name
        ) {
            // Map a property name to the numeric atom used by the X server.
            // https://xcb.freedesktop.org/manual/group__XCB____API.html#ga5c9806a2cfa188c38ed35bff51c60410
            auto cookie = xcb_intern_atom(
                connection,
                0,
                static_cast<uint16_t>(name.size()),
                name.data()
            );

            // Wait for and retrieve the InternAtom reply.
            // https://xcb.freedesktop.org/manual/group__XCB____API.html#ga235521be24c5a1c5f267150cfe175cca
            auto* reply = xcb_intern_atom_reply(connection, cookie, nullptr);
            if (!reply)
                return cc::error("failed to intern X atom '" + cc::string(name) + "'");

            auto atom = reply->atom;
            free(reply);

            if (atom == XCB_ATOM_NONE)
                return cc::error("X atom '" + cc::string(name) + "' does not exist");

            return atom;
        }
    }

    struct Window::Impl {
        ~Impl() {
            for (auto* event : m_PendingEvents)
                free(event);

            // Destroy the native X window.
            // https://xcb.freedesktop.org/manual/group__XCB____API.html#gab97f732d0d420de2e2c30b0af1751561
            if (m_Window != XCB_WINDOW_NONE)
                xcb_destroy_window(m_Connection, m_Window);

            // Close the connection to the X server.
            // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#gad562fe46469d419a81d5d9b20a659eaa
            if (m_Connection)
                xcb_disconnect(m_Connection);
        }

        xcb_generic_event_t* next_event() {
            auto evt = m_PendingEvents.try_pop_front();
            if (evt.has_value())
                return evt.value();

            // Return the next event without blocking if none is available.
            // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga3289f98c49afa3aa56f84f741557a434
            return xcb_poll_for_event(m_Connection);
        }

        xcb_generic_event_t* peek_next_event() {
            if (m_PendingEvents.empty()) {
                // Peek at the next event so a release/press repeat pair can be recognized.
                // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga3289f98c49afa3aa56f84f741557a434
                if (auto* event = xcb_poll_for_event(m_Connection))
                    m_PendingEvents.push_back(event);
            }

            return m_PendingEvents.empty() ? nullptr : m_PendingEvents.front();
        }

        void poll_events() {
            while (auto* event = next_event()) {
                // A zero response type is an asynchronous X protocol error
                if (event->response_type != 0) {
                    const auto type = static_cast<uint8_t>(event->response_type & 0x7F);

                    if (type == XCB_KEY_RELEASE) {
                        const auto* release = reinterpret_cast<const xcb_key_release_event_t*>(event);
                        auto* next          = reinterpret_cast<xcb_key_press_event_t*>(peek_next_event());

                        // X11 key auto-repeat is a release, immediately followed by a
                        // press of the same key at the same server time.
                        // Drop both so  the logical press/release edges remain correct.
                        if (next &&
                            (next->response_type & 0x7F) == XCB_KEY_PRESS &&
                            next->detail == release->detail &&
                            next->time == release->time)
                        {
                            (void)m_PendingEvents.pop_front(); // intentionally drop the event

                            append_text(next);

                            free(next);
                            free(event);

                            continue;
                        }

                        on_key(release, false);
                    }
                    else {
                        handle(type, event);
                    }
                }

                free(event);
            }

            // Check whether the connection has shut down because of a fatal error.
            // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga70a6bade94bd2824db552abcf5fbdbe3
            if (xcb_connection_has_error(m_Connection) != 0)
                m_CloseRequested = true;
        }

        void handle(uint8_t type, const xcb_generic_event_t* event) {
            using input::e_MouseButton;

            switch (type) {
            case XCB_CLIENT_MESSAGE: {
                const auto* message = reinterpret_cast<const xcb_client_message_event_t*>(event);

                if (message->window         == m_Window &&
                    message->format         == 32 &&
                    message->type           == m_WmProtocols &&
                    message->data.data32[0] == m_WmDeleteWindow
                ) {
                    m_CloseRequested = true;
                }

                break;
            }

            case XCB_DESTROY_NOTIFY: {
                const auto* destroy = reinterpret_cast<const xcb_destroy_notify_event_t*>(event);
                if (destroy->window == m_Window)
                    m_CloseRequested = true;

                break;
            }

            case XCB_CONFIGURE_NOTIFY: {
                const auto* configure = reinterpret_cast<const xcb_configure_notify_event_t*>(event);

                if (configure->window == m_Window) {
                    m_Width  = configure->width;
                    m_Height = configure->height;
                }

                break;
            }

            case XCB_MAP_NOTIFY: {
                const auto* map = reinterpret_cast<const xcb_map_notify_event_t*>(event);

                if (map->window == m_Window)
                    m_Mapped = true;

                break;
            }

            case XCB_UNMAP_NOTIFY: {
                const auto* unmap = reinterpret_cast<const xcb_unmap_notify_event_t*>(event);

                if (unmap->window == m_Window)
                    m_Mapped = false;

                break;
            }

            case XCB_KEY_PRESS:
                append_text(reinterpret_cast<const xcb_key_press_event_t*>(event));
                on_key(reinterpret_cast<const xcb_key_press_event_t*>(event), true);
                break;

            case XCB_MOTION_NOTIFY: {
                const auto* motion = reinterpret_cast<const xcb_motion_notify_event_t*>(event);
                if (!m_InputState || motion->event != m_Window)
                    break;

                auto old_position = m_InputState->m_Mouse.m_Position;
                m_InputState->m_Mouse.m_Position = tg::pos2i {
                    motion->event_x,
                    motion->event_y
                };

                if (!m_HasPosition)
                    m_HasPosition = true;
                else
                    m_InputState->m_Mouse.m_Delta += m_InputState->m_Mouse.m_Position - old_position;

                break;
            }

            case XCB_BUTTON_PRESS:
            case XCB_BUTTON_RELEASE: {
                const auto* button = reinterpret_cast<const xcb_button_press_event_t*>(event);
                if (!m_InputState || button->event != m_Window)
                    break;

                const bool pressed = type == XCB_BUTTON_PRESS;

                if (button->detail == 4 || button->detail == 5) {
                    // X11 reports each wheel notch as a press/release pair of button 4 (up) or 5 (down)
                    if (pressed) {
                        const float delta = button->detail == 4 ? 1.0f : -1.0f;

                        m_FrameInput.m_Wheel               += delta;
                        m_InputState->m_Mouse.m_WheelDelta += delta;
                    }

                    break;
                }

                e_MouseButton mapped = e_MouseButton::count;
                switch (button->detail) {
                case 1: mapped = e_MouseButton::left;   break;
                case 2: mapped = e_MouseButton::middle; break;
                case 3: mapped = e_MouseButton::right;  break;
                default: break;
                }

                if (mapped == e_MouseButton::count)
                    break;

                if (pressed)
                    m_InputState->m_Mouse[mapped].press();
                else
                    m_InputState->m_Mouse[mapped].release();

                break;
            }

            case XCB_FOCUS_OUT: {
                const auto* focus = reinterpret_cast<const xcb_focus_out_event_t*>(event);
                if (focus->event != m_Window)
                    break;

                if (m_InputState)
                    m_InputState->release_all();

                m_HasPosition = false;

                break;
            }

            case XCB_MAPPING_NOTIFY:
                load_keyboard_map(); // user switched layouts
                break;

            default:
                break;
            }
        }

        void on_key(const xcb_key_press_event_t* event, bool pressed) {
            if (!m_InputState            ||
                event->event != m_Window ||
                event->detail < 8
            )
                return;

            // Core X11 keycodes on the evdev/XKB keyboard map are evdev codes + 8.
            auto key = input::key_from_evdev_code(static_cast<uint16_t>(event->detail - 8));
            if (!key.has_value())
                return;

            if (pressed)
                m_InputState->m_Keyboard[key.value()].press();
            else
                m_InputState->m_Keyboard[key.value()].release();
        }

        void load_keyboard_map() {
            // https://xcb.freedesktop.org/manual/group__XCB____API.html (GetKeyboardMapping)
            const xcb_setup_t* setup = xcb_get_setup(m_Connection);
            auto cookie = xcb_get_keyboard_mapping(
                m_Connection,
                setup->min_keycode,
                static_cast<uint8_t>(setup->max_keycode - setup->min_keycode + 1)
            );

            auto* reply = xcb_get_keyboard_mapping_reply(m_Connection, cookie, nullptr);
            if (!reply)
                return; // no text input (keys will still work)

            auto* syms         = xcb_get_keyboard_mapping_keysyms(reply);
            auto  keysym_count = xcb_get_keyboard_mapping_keysyms_length(reply);

            m_Keysyms.assign(syms, syms + keysym_count);
            m_MinKeycode        = setup->min_keycode;
            m_KeysymsPerKeycode = reply->keysyms_per_keycode;

            free(reply);
        }

        // NOTE this is slightly simplified and doesn't handle caps lock
        void append_text(const xcb_key_press_event_t* event) {
            if (event->event != m_Window ||
                (event->state & (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1))) // ctrl / alt shortcuts aren't text
                return;

            size_t num_syms = m_KeysymsPerKeycode;
            if (num_syms == 0 || event->detail < m_MinKeycode)
                return;

            size_t base = static_cast<size_t>(event->detail - m_MinKeycode) * num_syms;
            if (base + num_syms > m_Keysyms.size())
                return;

            // column 0 is the plain keysym, and column 1 the shifted one
            xcb_keysym_t symbol = m_Keysyms[base];
            if ((event->state & XCB_MOD_MASK_SHIFT) &&
                num_syms > 1 &&
                !!m_Keysyms[base + 1]
            )
                symbol = m_Keysyms[base + 1];

            // keysyms 0x20 - 0x7E, as well as 0xA0 - 0xFF are Latin-1 codepoints; 0x0100'0000 + cp is Unicode
            char32_t codepoint = 0;
            if (
                (symbol >= 0x20 && symbol <= 0x7E) ||
                (symbol >= 0xA0 && symbol <= 0xFF)
            )
                codepoint = symbol;
            else if ((symbol & 0xFF00'0000) == 0x0100'0000)
                codepoint = symbol & 0x00FF'FFFF;

            if (codepoint >= 0x20)
                m_FrameInput.m_Text.push_back(codepoint);
        }

        xcb_connection_t* m_Connection     = nullptr;
        xcb_window_t      m_Window         = XCB_WINDOW_NONE;
        xcb_atom_t        m_WmProtocols    = XCB_ATOM_NONE;
        xcb_atom_t        m_WmDeleteWindow = XCB_ATOM_NONE;

        cc::ringbuffer<xcb_generic_event_t*> m_PendingEvents;

        int                       m_Width          = 0;
        int                       m_Height         = 0;
        bool                      m_Mapped         = false;
        bool                      m_CloseRequested = false;
        bool                      m_HasPosition    = false; // skips the first mouse-motion delta
        input::InputState*        m_InputState     = nullptr;
        FrameInput                m_FrameInput;
        std::vector<xcb_keysym_t> m_Keysyms;
        uint8_t                   m_MinKeycode        = 0;
        uint8_t                   m_KeysymsPerKeycode = 0;
    };

    cc::result<Window> Window::create(const WindowDesc& desc) {
        if (desc.m_Width  <= 0         ||
            desc.m_Height <= 0         ||
            desc.m_Width  > UINT16_MAX ||
            desc.m_Height > UINT16_MAX
        )
            return cc::error("window dimensions must be between 1 and 65535");

        int screen_number = 0;
        // Connect to the X server selected by DISPLAY and choose its default screen.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga094470586356d1764e69c9a1882966c3
        auto* connection = xcb_connect(nullptr, &screen_number);
        if (!connection)
            return cc::error("failed to allocate an X connection");

        // Check whether the initial connection succeeded.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga70a6bade94bd2824db552abcf5fbdbe3
        if (const int error = xcb_connection_has_error(connection); error != 0) {
            auto message = connection_error_message(error);
            // Close the failed connection.
            // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#gad562fe46469d419a81d5d9b20a659eaa
            xcb_disconnect(connection);

            return cc::error(message);
        }

        auto result = cc::make_unique<Impl>();
        result->m_Connection = connection;
        result->m_Width  = desc.m_Width;
        result->m_Height = desc.m_Height;

        // Read the server capabilities and screen information from the connection handshake.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#gaff17d9fb3ea142975ca225a89ac2a4df
        auto* setup = xcb_get_setup(connection);
        if (!setup) {
            result->m_Connection = nullptr;
            // Close the connection after the setup query failed.
            // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#gad562fe46469d419a81d5d9b20a659eaa
            xcb_disconnect(connection);

            return cc::error("failed to read the X server setup");
        }

        // Create an iterator over the screens advertised by the X server.
        // https://xcb.freedesktop.org/manual/group__XCB____API.html#ga8a03b50540243282d5e453c2248a5840
        auto screens = xcb_setup_roots_iterator(setup);
        if (screens.rem == 0 || screen_number < 0) {
            result->m_Connection = nullptr;
            // Close the connection when no usable screen exists.
            // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#gad562fe46469d419a81d5d9b20a659eaa
            xcb_disconnect(connection);

            return cc::error("the X server has no usable screen");
        }

        for (int i = 0; i < screen_number && screens.rem > 0; ++i) {
            // Advance the iterator to the requested screen.
            // https://xcb.freedesktop.org/manual/group__XCB____API.html#ga59cff0d119ca040f77e24510f15445e1
            xcb_screen_next(&screens);
        }

        if (screens.rem == 0) {
            result->m_Connection = nullptr;
            // Close the connection when the selected screen does not exist.
            // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#gad562fe46469d419a81d5d9b20a659eaa
            xcb_disconnect(connection);

            return cc::error("the selected X screen does not exist");
        }

        auto* screen = screens.data;

        auto wm_protocols = intern_atom(connection, "WM_PROTOCOLS");
        if (wm_protocols.has_error())
            return cc::error(wm_protocols.error().message());

        auto wm_delete_window = intern_atom(connection, "WM_DELETE_WINDOW");
        if (wm_delete_window.has_error())
            return cc::error(wm_delete_window.error().message());

        auto wm_name = intern_atom(connection, "WM_NAME");
        if (wm_name.has_error())
            return cc::error(wm_name.error().message());

        auto net_wm_name = intern_atom(connection, "_NET_WM_NAME");
        if (net_wm_name.has_error())
            return cc::error(net_wm_name.error().message());

        auto utf8_string = intern_atom(connection, "UTF8_STRING");
        if (utf8_string.has_error())
            return cc::error(utf8_string.error().message());

        result->m_WmProtocols    = wm_protocols.value();
        result->m_WmDeleteWindow = wm_delete_window.value();
        // Allocate a unique X resource ID for the new window.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga3208afc306e3c564435a6ecbaddf80d1
        result->m_Window         = xcb_generate_id(connection);

        if (result->m_Window == XCB_WINDOW_NONE)
            return cc::error("failed to allocate an X window id");

        constexpr uint32_t event_mask =
            XCB_EVENT_MASK_KEY_PRESS        |
            XCB_EVENT_MASK_KEY_RELEASE      |
            XCB_EVENT_MASK_BUTTON_PRESS     |
            XCB_EVENT_MASK_BUTTON_RELEASE   |
            XCB_EVENT_MASK_POINTER_MOTION   |
            XCB_EVENT_MASK_STRUCTURE_NOTIFY |
            XCB_EVENT_MASK_FOCUS_CHANGE;

        // owner_events is false and ButtonPress is selected, which means that
        // X11 establishes an implicit pointer grab on the first button press
        // and releases it when the last button is released, matching
        // SetCapture on Win32.
        const uint32_t values[] = {
            screen->black_pixel,
            screen->black_pixel,
            event_mask
        };

        // Create an unmapped InputOutput window; the checked form records errors for xcb_request_check.
        // https://xcb.freedesktop.org/manual/group__XCB____API.html#gaf0340ee356297c01c8cf507a3d65186e
        auto create_cookie = xcb_create_window_checked(
            connection,
            screen->root_depth,
            result->m_Window,
            screen->root,
            0,
            0,
            static_cast<uint16_t>(desc.m_Width),
            static_cast<uint16_t>(desc.m_Height),
            0,
            XCB_WINDOW_CLASS_INPUT_OUTPUT,
            screen->root_visual,
            XCB_CW_BACK_PIXEL   |
            XCB_CW_BORDER_PIXEL |
            XCB_CW_EVENT_MASK,
            values
        );

        // Wait for the CreateWindow request and return its asynchronous error, if any.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga3ee7f1ad9cf0a9f1716d5c22405598fc
        if (auto* error = xcb_request_check(connection, create_cookie)) {
            auto message = request_error_message(error);
            free(error);
            return cc::error(message);
        }

        // Advertise WM_DELETE_WINDOW through the WM_PROTOCOLS window property.
        // https://xcb.freedesktop.org/manual/group__XCB____API.html#gafea6075406ff7180b9a9495ba0ab247d
        xcb_change_property(
            connection,
            XCB_PROP_MODE_REPLACE,
            result->m_Window,
            result->m_WmProtocols,
            XCB_ATOM_ATOM,
            32,
            1,
            &result->m_WmDeleteWindow
        );

        // Set the legacy WM_NAME title property.
        // https://xcb.freedesktop.org/manual/group__XCB____API.html#gafea6075406ff7180b9a9495ba0ab247d
        xcb_change_property(
            connection,
            XCB_PROP_MODE_REPLACE,
            result->m_Window,
            wm_name.value(),
            XCB_ATOM_STRING,
            8,
            static_cast<uint32_t>(desc.m_Title.size()),
            desc.m_Title.data()
        );

        // Set the modern UTF-8 _NET_WM_NAME title property.
        // https://xcb.freedesktop.org/manual/group__XCB____API.html#gafea6075406ff7180b9a9495ba0ab247d
        xcb_change_property(
            connection,
            XCB_PROP_MODE_REPLACE,
            result->m_Window,
            net_wm_name.value(),
            utf8_string.value(),
            8,
            static_cast<uint32_t>(desc.m_Title.size()),
            desc.m_Title.data()
        );

        // Map the window so it can appear on screen; the checked form records errors.
        // https://xcb.freedesktop.org/manual/group__XCB____API.html#ga711af8084fc68f8f4f3740811dc482c1
        auto map_cookie = xcb_map_window_checked(connection, result->m_Window);
        // Wait for the MapWindow request and return its asynchronous error, if any.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga3ee7f1ad9cf0a9f1716d5c22405598fc
        if (auto* error = xcb_request_check(connection, map_cookie)) {
            auto message = request_error_message(error);
            free(error);

            return cc::error(message);
        }

        result->m_Mapped = true;
        // Flush buffered requests to the X server.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga9361ead09eb756ba9cc8953c4569a789
        xcb_flush(connection);

        // Check whether flushing exposed a fatal connection error.
        // https://xcb.freedesktop.org/manual/group__XCB__Core__API.html#ga70a6bade94bd2824db552abcf5fbdbe3
        if (const int error = xcb_connection_has_error(connection); error != 0)
            return cc::error(connection_error_message(error));

        // load the keyboard map so that we can handle text input
        result->load_keyboard_map();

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
        m_Impl->m_FrameInput = {};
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
        if (!m_Impl->m_Mapped)
            return tg::vec2i { 0, 0 };

        return tg::vec2i {
            m_Impl->m_Width,
            m_Impl->m_Height
        };
    }

    const FrameInput& Window::frame_input() const {
        return m_Impl->m_FrameInput;
    }

    NativeWindow Window::native() const {
        NativeWindow result = {};

        result.m_Discriminator = NativeWindow::e_Discriminator::linux_xcb;
        result.m_XcbConnection = m_Impl->m_Connection;
        result.m_XcbWindow     = m_Impl->m_Window;

        return result;
    }
}

#endif
