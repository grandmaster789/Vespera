#include "../platform.h"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_WINDOWS

#include <cstdint>

#include "platform_windows.h"

#include <clean-core/string/string_view.hh>

namespace {
    // FormatMessage output lives in a small ring of thread-local buffers
    // so the returned view stays valid across a few consecutive calls on the same thread.
    cc::string_view os_error_message(int32_t code) {
        thread_local char     buffers[4][256] = {};
        thread_local unsigned next            = 0;

        char* buf = buffers[next++ % 4];

        // https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-formatmessagea
        DWORD n = FormatMessageA(
            FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr,
            static_cast<DWORD>(code),
            MAKELANGID(
                LANG_NEUTRAL,
                SUBLANG_DEFAULT
            ),
            buf,
            sizeof(buffers[0]),
            nullptr
        );

        // Strip trailing "\r\n." that FormatMessage appends.
        while (n > 0 &&
            (buf[n - 1] == '\r' ||
             buf[n - 1] == '\n' ||
             buf[n - 1] == '.'  ||
             buf[n - 1] == ' ')
        )
            --n;

        if (n == 0)
            return "unknown win32 error";

        return cc::string_view { buf, n };
    }
}

namespace vespera::platform {
    [[nodiscard]] cc::string_view last_os_error_message() noexcept {
        return os_error_message(GetLastError());
    }
}

#endif