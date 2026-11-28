#ifndef VESPERA_PLATFORM_ERROR_H
#define VESPERA_PLATFORM_ERROR_H

#include <string_view>

namespace vespera::platform {
    // Native OS error codes converted to readable strings:
    //  errno on Linux
    //  GetLastError()/WSAGetLastError() codes on Windows
    [[nodiscard]] std::string_view last_os_error_message() noexcept;
}

#endif
