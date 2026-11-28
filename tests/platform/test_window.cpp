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

#elif VESPERA_PLATFORM == VESPERA_PLATFORM_LINUX

#include <platform/linux/platform_linux.h>

void platform_specific_close(vespera::platform::NativeWindow native) {
    using vespera::platform::NativeWindow;

    CC_ASSERT_ALWAYS(native.m_Discriminator == NativeWindow::e_Discriminator::linux_xcb, "Expected the xcb field active");
    // TODO: Implement this
}

void platform_specific_keypress(vespera::platform::NativeWindow native) {
}

void platform_specific_keyrelease(vespera::platform::NativeWindow native) {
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

    auto win = Window::create({
        .m_Title  = "Test",
        .m_Width  = 320,
        .m_Height = 240
    });
    CC_ASSERT_ALWAYS(win.has_value(), "Window creation should succeed");

    InputState is;
    for (int i = 0; i < 10; ++i)
        win->poll_events(is);
    CC_ASSERT_ALWAYS(!win->close_requested(), "Window should keep open");

    auto native = win->native();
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
        win->poll_events(is);
        if (is.m_Keyboard[vespera::input::e_Key::w].m_Pressed)
            break;
    }
    CC_ASSERT_ALWAYS(is.m_Keyboard[vespera::input::e_Key::w].m_Pressed, "Expecting platform-specific keypress messages to manipulate the keyboard state");

    platform_specific_keyrelease(native);
    for (int i = 0; i < 100 && !win->close_requested(); ++i) {
        win->poll_events(is);
        if (is.m_Keyboard[vespera::input::e_Key::w].m_Released)
            break;
    }
    CC_ASSERT_ALWAYS(is.m_Keyboard[vespera::input::e_Key::w].m_Released, "Expecting platform-specific keyrelease messages to manipulate the keyboard state");

    platform_specific_close(native);
    for (int i = 0; i < 100 && !win->close_requested(); ++i)
        win->poll_events(is);
    CC_ASSERT_ALWAYS(win->close_requested(), "the close message is honoured");

    return 0;
}