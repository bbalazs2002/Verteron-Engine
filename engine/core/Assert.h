#pragma once

// Assertions. VT_ASSERT is compiled out in release builds; VT_VERIFY always evaluates its condition.

#include <string_view>

#include "core/Base.h"

namespace vt::detail {

[[noreturn]] void AssertionFailed(const char* expression, std::string_view message, const char* file, int line);

} // namespace vt::detail

#define VT_VERIFY(condition, message)                                                                                  \
    do {                                                                                                               \
        if (!(condition)) [[unlikely]] {                                                                               \
            ::vt::detail::AssertionFailed(#condition, (message), __FILE__, __LINE__);                                  \
        }                                                                                                              \
    } while (false)

#if VT_DEBUG
#define VT_ASSERT(condition, message) VT_VERIFY(condition, message)
#else
#define VT_ASSERT(condition, message)                                                                                  \
    do {                                                                                                               \
        (void)sizeof(condition);                                                                                       \
    } while (false)
#endif
