#pragma once

#include <functional>

#include "core/Base.h"
#include "core/reflection/Reflection.h"

namespace vt {

// An entity is an index into the world's record table plus a generation that detects stale ids.
struct Entity {
    u32 index = 0;
    u32 generation = 0; // 0 = null entity

    constexpr bool IsNull() const { return generation == 0; }
    constexpr explicit operator bool() const { return !IsNull(); }
    friend constexpr bool operator==(Entity a, Entity b) = default;
};

constexpr Entity kNullEntity{};

VT_DECLARE_FIELD_TYPE(Entity, Entity);

} // namespace vt

template <>
struct std::hash<vt::Entity> {
    std::size_t operator()(vt::Entity e) const noexcept {
        return std::hash<vt::u64>{}((static_cast<vt::u64>(e.generation) << 32) | e.index);
    }
};
