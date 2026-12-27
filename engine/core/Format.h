#pragma once

// Minimal "{}" placeholder formatting (std::format is not available on every supported toolchain).

#include <sstream>
#include <string>
#include <string_view>

#include "core/Base.h"

namespace vt {

namespace detail {

inline void FormatTo(std::ostringstream& out, std::string_view fmt) {
    out << fmt;
}

template <typename T, typename... Rest>
void FormatTo(std::ostringstream& out, std::string_view fmt, const T& value, const Rest&... rest) {
    const usize pos = fmt.find("{}");
    if (pos == std::string_view::npos) {
        out << fmt;
        return;
    }
    out << fmt.substr(0, pos) << value;
    FormatTo(out, fmt.substr(pos + 2), rest...);
}

} // namespace detail

// Replaces each "{}" in fmt with the next argument, using operator<<.
template <typename... Args>
std::string Format(std::string_view fmt, const Args&... args) {
    std::ostringstream out;
    detail::FormatTo(out, fmt, args...);
    return out.str();
}

} // namespace vt
