#pragma once

// Minimal placeholder formatting (std::format is not available on every supported toolchain): "{}" and
// "{:.Nf}" (fixed, N decimals). Any other "{:...}" spec prints the value as "{}" does.

#include <ios>
#include <sstream>
#include <string>
#include <string_view>

#include "core/Base.h"

namespace vt {

namespace detail {

inline void FormatTo(std::ostringstream& out, std::string_view fmt) {
    out << fmt;
}

// The next placeholder: "{" followed by "}" or ":" (other braces are text). Returns npos if none.
inline usize FindPlaceholder(std::string_view fmt) {
    for (usize pos = fmt.find('{'); pos != std::string_view::npos; pos = fmt.find('{', pos + 1)) {
        if (pos + 1 < fmt.size() && (fmt[pos + 1] == '}' || fmt[pos + 1] == ':') &&
            fmt.find('}', pos + 1) != std::string_view::npos) {
            return pos;
        }
    }
    return std::string_view::npos;
}

// Writes one value; `spec` is the text between ":" and "}" (empty for "{}").
template <typename T>
void WriteValue(std::ostringstream& out, std::string_view spec, const T& value) {
    int decimals = -1;
    if (spec.size() >= 3 && spec.front() == '.' && spec.back() == 'f') {
        decimals = 0;
        for (const char c : spec.substr(1, spec.size() - 2)) {
            if (c < '0' || c > '9' || decimals > 30) {
                decimals = -1;
                break;
            }
            decimals = decimals * 10 + (c - '0');
        }
    }
    if (decimals < 0) {
        out << value;
        return;
    }
    const std::ios_base::fmtflags flags = out.flags();
    const std::streamsize precision = out.precision();
    out << std::fixed;
    out.precision(decimals);
    out << value;
    out.flags(flags);
    out.precision(precision);
}

template <typename T, typename... Rest>
void FormatTo(std::ostringstream& out, std::string_view fmt, const T& value, const Rest&... rest) {
    const usize pos = FindPlaceholder(fmt);
    if (pos == std::string_view::npos) {
        out << fmt;
        return;
    }
    const usize close = fmt.find('}', pos + 1);
    const std::string_view spec = fmt[pos + 1] == ':' ? fmt.substr(pos + 2, close - pos - 2) : std::string_view();
    out << fmt.substr(0, pos);
    WriteValue(out, spec, value);
    FormatTo(out, fmt.substr(close + 1), rest...);
}

} // namespace detail

// Replaces each placeholder in fmt with the next argument, using operator<<.
template <typename... Args>
std::string Format(std::string_view fmt, const Args&... args) {
    std::ostringstream out;
    detail::FormatTo(out, fmt, args...);
    return out.str();
}

} // namespace vt
