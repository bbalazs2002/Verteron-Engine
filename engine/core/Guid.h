#pragma once

// 128-bit globally unique identifier (random, RFC 4122 version 4). Assets are referenced by GUID, so
// renaming or moving a file never breaks references to it.

#include <functional>
#include <string>
#include <string_view>

#include "core/Base.h"

namespace vt {

struct Guid {
    u64 high = 0;
    u64 low = 0;

    static Guid Generate();
    // Parses the canonical form "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" (case-insensitive).
    static bool Parse(std::string_view text, Guid& out);

    bool IsNull() const { return high == 0 && low == 0; }
    std::string ToString() const; // lowercase canonical form

    friend constexpr bool operator==(const Guid&, const Guid&) = default;
};

} // namespace vt

template <>
struct std::hash<vt::Guid> {
    std::size_t operator()(const vt::Guid& guid) const noexcept {
        return std::hash<vt::u64>{}(guid.high ^ (guid.low * 0x9E3779B97F4A7C15ull));
    }
};
