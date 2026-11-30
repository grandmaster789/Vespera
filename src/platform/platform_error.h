#ifndef VESPERA_PLATFORM_ERROR_H
#define VESPERA_PLATFORM_ERROR_H

#include <clean-core/string/string_view.hh>

namespace vespera::platform {
    // Native OS error codes converted to readable strings:
    //  errno on Linux
    //  GetLastError()/WSAGetLastError() codes on Windows
    [[nodiscard]] cc::string_view last_os_error_message() noexcept;
}

#endif
