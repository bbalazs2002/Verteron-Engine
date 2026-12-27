#pragma once

// Fundamental types and macros used by every engine module.

#include <cstddef>
#include <cstdint>

namespace vt {

using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using f32 = float;
using f64 = double;
using usize = std::size_t;

} // namespace vt

#if defined(__EMSCRIPTEN__)
#define VT_PLATFORM_WEB 1
#else
#define VT_PLATFORM_WEB 0
#endif

#if !defined(NDEBUG)
#define VT_DEBUG 1
#else
#define VT_DEBUG 0
#endif

#if defined(_MSC_VER)
#define VT_FORCE_INLINE __forceinline
#else
#define VT_FORCE_INLINE inline __attribute__((always_inline))
#endif

// Disallows copying; used by types that own resources.
#define VT_NON_COPYABLE(Type)                                                                                          \
    Type(const Type&) = delete;                                                                                        \
    Type& operator=(const Type&) = delete

// Disallows copying and moving; used by types whose address must stay stable.
#define VT_NON_MOVABLE(Type)                                                                                           \
    VT_NON_COPYABLE(Type);                                                                                             \
    Type(Type&&) = delete;                                                                                             \
    Type& operator=(Type&&) = delete
