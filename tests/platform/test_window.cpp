#include <platform/window.h>
#include <platform/platform.h>
#include <input/input.h>
#include <core/engine.h>

#include "clean-core/common/assert.hh"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_WINDOWS
    #include <platform/windows/platform_windows.h>

void platform_specific_close(vespera::platform::NativeWindow native) {
    using vespera::platform::NativeWindow;

    CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::windows, "Expected the hwnd field active");
    PostMessageW(static_cast<HWND>(native.m_Hwnd), WM_CLOSE, 0, 0);
}

void platform_specific_keypress(vespera::platform::NativeWindow native) {
    using vespera::platform::NativeWindow;

    CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::windows, "Expected the hwnd field active");
    PostMessageW(static_cast<HWND>(native.m_Hwnd), WM_KEYDOWN, 'W', (0x11 << 16) | 1);
}

void platform_specific_keyrelease(vespera::platform::NativeWindow native) {
    using vespera::platform::NativeWindow;

    CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::windows, "Expected the hwnd field active");
    PostMessageW(static_cast<HWND>(native.m_Hwnd), WM_KEYUP, 'W', (0x11 << 16) | 1);
}

void platform_specific_wheel_up(vespera::platform::NativeWindow native) {
    using vespera::platform::NativeWindow;

    CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::windows, "Expected the hwnd field active");
    PostMessageW(static_cast<HWND>(native.m_Hwnd), WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
}

#elif VESPERA_PLATFORM == VESPERA_PLATFORM_LINUX

#include <platform/linux/platform_linux.h>
#include <linux/input-event-codes.h>

#include <cstdlib>

namespace {
    xcb_atom_t intern_atom(xcb_connection_t* connection, const char* name, std::uint16_t length) {
        auto cookie = xcb_intern_atom(connection, 0, length, name);
        auto* reply = xcb_intern_atom_reply(connection, cookie, nullptr);
        CC_ASSERT_ALWAYS(reply != nullptr, "Expected the X atom reply");

        auto atom = reply->atom;
        std::free(reply);
        return atom;
    }

    void send_key_event(vespera::platform::NativeWindow native, bool pressed) {
        using vespera::platform::NativeWindow;

        CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::linux_xcb, "Expected the xcb field active");
        auto* connection = static_cast<xcb_connection_t*>(native.m_XcbConnection);
        auto window = static_cast<xcb_window_t>(native.m_XcbWindow);
        auto screens = xcb_setup_roots_iterator(xcb_get_setup(connection));

        xcb_key_press_event_t event {};
        event.response_type = (pressed ? XCB_KEY_PRESS : XCB_KEY_RELEASE) | 0x80;
        event.detail = KEY_W + 8;
        event.time = XCB_CURRENT_TIME;
        event.root = screens.data->root;
        event.event = window;
        event.same_screen = 1;

        auto cookie = xcb_send_event_checked(
            connection,
            0,
            window,
            pressed ? XCB_EVENT_MASK_KEY_PRESS : XCB_EVENT_MASK_KEY_RELEASE,
            reinterpret_cast<const char*>(&event)
        );
        auto* error = xcb_request_check(connection, cookie);
        CC_ASSERT_ALWAYS(error == nullptr, "Expected the synthetic key event to be accepted");
        std::free(error);
        xcb_flush(connection);
    }
}

void platform_specific_close(vespera::platform::NativeWindow native) {
    using vespera::platform::NativeWindow;

    CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::linux_xcb, "Expected the xcb field active");
    auto* connection = static_cast<xcb_connection_t*>(native.m_XcbConnection);
    auto window = static_cast<xcb_window_t>(native.m_XcbWindow);

    auto protocols = intern_atom(connection, "WM_PROTOCOLS", sizeof("WM_PROTOCOLS") - 1);
    auto delete_window = intern_atom(connection, "WM_DELETE_WINDOW", sizeof("WM_DELETE_WINDOW") - 1);

    xcb_client_message_event_t event {};
    event.response_type = XCB_CLIENT_MESSAGE | 0x80;
    event.format = 32;
    event.window = window;
    event.type = protocols;
    event.data.data32[0] = delete_window;
    event.data.data32[1] = XCB_CURRENT_TIME;

    auto cookie = xcb_send_event_checked(
        connection,
        0,
        window,
        XCB_EVENT_MASK_NO_EVENT,
        reinterpret_cast<const char*>(&event)
    );
    auto* error = xcb_request_check(connection, cookie);
    CC_ASSERT_ALWAYS(error == nullptr, "Expected the synthetic close event to be accepted");
    std::free(error);
    xcb_flush(connection);
}

void platform_specific_keypress(vespera::platform::NativeWindow native) {
    send_key_event(native, true);
}

void platform_specific_keyrelease(vespera::platform::NativeWindow native) {
    send_key_event(native, false);
}

void platform_specific_wheel_up(vespera::platform::NativeWindow native) {
    using vespera::platform::NativeWindow;

    CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::linux_xcb, "Expected the xcb field active");
    auto* connection = static_cast<xcb_connection_t*>(native.m_XcbConnection);
    auto window = static_cast<xcb_window_t>(native.m_XcbWindow);
    auto screens = xcb_setup_roots_iterator(xcb_get_setup(connection));

    // X11 reports a wheel notch up as a press of button 4
    xcb_button_press_event_t event {};
    event.response_type = XCB_BUTTON_PRESS | 0x80;
    event.detail = 4;
    event.time = XCB_CURRENT_TIME;
    event.root = screens.data->root;
    event.event = window;
    event.same_screen = 1;

    auto cookie = xcb_send_event_checked(
        connection,
        0,
        window,
        XCB_EVENT_MASK_BUTTON_PRESS,
        reinterpret_cast<const char*>(&event)
    );
    auto* error = xcb_request_check(connection, cookie);
    CC_ASSERT_ALWAYS(error == nullptr, "Expected the synthetic button event to be accepted");
    std::free(error);
    xcb_flush(connection);
}

#else
#error "Unsupported platform"
#endif


int main() {
    using vespera::core::Engine;
    using vespera::input::InputState;
    using vespera::platform::Window;
    using vespera::platform::NativeWindow;

    Engine engine;

    auto win_result = Window::create({
        .m_Title  = "Test",
        .m_Width  = 320,
        .m_Height = 240
    });
    CC_ASSERT_ALWAYS(win_result.has_value(), "Window creation should succeed");

    auto win = std::move(win_result.value());

    InputState is;
    for (int i = 0; i < 10; ++i)
        win.poll_events(is);
    CC_ASSERT_ALWAYS(!win.close_requested(), "Window should keep open");

    auto native = win.native();
    switch (native.m_Discriminator) {
        case NativeWindow::e_Discriminator::windows:
            CC_ASSERT_ALWAYS(native.m_Hwnd != nullptr, "The active native handle should be non-null");
            break;

        case NativeWindow::e_Discriminator::linux_xcb:
            CC_ASSERT_ALWAYS(native.m_XcbConnection != nullptr, "The active native handle should be non-null");
            break;

        default:
            CC_ASSERT_ALWAYS(false, "The active native handle should be non-null");
    }

    platform_specific_keypress(native);
    for (int i = 0; i < 100; ++i) {
        win.poll_events(is);
        if (is.m_Keyboard[vespera::input::e_Key::w].m_Pressed)
            break;
    }
    CC_ASSERT_ALWAYS(is.m_Keyboard[vespera::input::e_Key::w].m_Pressed, "Expecting platform-specific keypress messages to manipulate the keyboard state");

    platform_specific_keyrelease(native);
    for (int i = 0; i < 100 && !win.close_requested(); ++i) {
        win.poll_events(is);
        if (is.m_Keyboard[vespera::input::e_Key::w].m_Released)
            break;
    }
    CC_ASSERT_ALWAYS(is.m_Keyboard[vespera::input::e_Key::w].m_Released, "Expecting platform-specific keyrelease messages to manipulate the keyboard state");

    // the wheel reaches both the game's input state and the per-frame input ImGui reads
    platform_specific_wheel_up(native);
    for (int i = 0; i < 100; ++i) {
        win.poll_events(is);
        if (win.frame_input().m_Wheel != 0.0f)
            break;
    }
    CC_ASSERT_ALWAYS(win.frame_input().m_Wheel == 1.0f,  "Expecting a wheel notch up in the frame input");
    CC_ASSERT_ALWAYS(is.m_Mouse.m_WheelDelta    == 1.0f, "Expecting a wheel notch up in the mouse state");

    platform_specific_close(native);
    for (int i = 0; i < 100 && !win.close_requested(); ++i)
        win.poll_events(is);
    CC_ASSERT_ALWAYS(win.close_requested(), "the close message is honoured");

    return 0;
}