#pragma once

// Field-level reflection for components. It drives the editor inspector, serialization, hot-reload
// state transfer and data migration. Register a type with VT_COMPONENT (see ecs/Component.h).

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <string_view>
#include <type_traits>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/Base.h"

namespace vt {

enum class FieldType : u8 { Unknown, Bool, I32, U32, F32, F64, Vec2, Vec3, Vec4, Quat, Mat4, Entity, String };

// Inline, fixed-capacity UTF-8 string (components are plain data: no heap pointers). Always zero
// terminated; text longer than N - 1 bytes is cut at a code point boundary.
template <usize N>
struct FixedString {
    static_assert(N >= 2);
    char text[N] = {};

    FixedString() = default;
    // Implicit from anything string-like (literals, std::string, string_view): one conversion, so that
    // aggregates such as Name{"Sun"} work.
    template <typename S>
        requires std::convertible_to<const S&, std::string_view>
    FixedString(const S& value) { // NOLINT(google-explicit-constructor)
        Assign(std::string_view(value));
    }

    void Assign(std::string_view value) {
        usize length = std::min(value.size(), N - 1);
        while (length > 0 && length < value.size() && (static_cast<u8>(value[length]) & 0xC0) == 0x80) {
            --length; // do not split a multi-byte sequence
        }
        std::memcpy(text, value.data(), length);
        std::memset(text + length, 0, N - length);
    }
    std::string_view View() const { return std::string_view(text, ::strnlen(text, N)); }
    bool Empty() const { return text[0] == '\0'; }
    static constexpr usize Capacity() { return N; } // including the terminator
};

// Asset kinds a u32 field can refer to (the inspector shows a picker instead of a number).
enum class AssetKind : u8 { None, Mesh, Material, Curve, Animation };

std::string_view ToString(FieldType type);

struct FieldAttributes {
    bool hasRange = false;
    f32 rangeMin = 0.0f;
    f32 rangeMax = 0.0f;
    bool hidden = false;   // not shown in the inspector
    bool readOnly = false; // shown but not editable
    bool color = false;    // Vec3/Vec4: edited with a colour picker (linear values)
    const char* enumNames = nullptr; // U32/I32: names of the values 0, 1, ... separated by '\0', ending "\0\0"
    AssetKind asset = AssetKind::None; // U32: index into the mesh pool, the material table, the curves or the clips
};

struct FieldInfo {
    std::string_view name;
    FieldType type = FieldType::Unknown;
    u32 offset = 0;
    u32 size = 0;
    FieldAttributes attributes;
};

// Maps a C++ type to a FieldType. Other modules extend it by specialization (open/closed principle).
template <typename T>
struct FieldTypeTraits {
    static constexpr FieldType kType = FieldType::Unknown;
};

#define VT_DECLARE_FIELD_TYPE(CppType, Enum)                                                                           \
    template <>                                                                                                        \
    struct FieldTypeTraits<CppType> {                                                                                  \
        static constexpr FieldType kType = FieldType::Enum;                                                            \
    }

VT_DECLARE_FIELD_TYPE(bool, Bool);
VT_DECLARE_FIELD_TYPE(i32, I32);
VT_DECLARE_FIELD_TYPE(u32, U32);
VT_DECLARE_FIELD_TYPE(f32, F32);
VT_DECLARE_FIELD_TYPE(f64, F64);
VT_DECLARE_FIELD_TYPE(glm::vec2, Vec2);
VT_DECLARE_FIELD_TYPE(glm::vec3, Vec3);
VT_DECLARE_FIELD_TYPE(glm::vec4, Vec4);
VT_DECLARE_FIELD_TYPE(glm::quat, Quat);
VT_DECLARE_FIELD_TYPE(glm::mat4, Mat4);

template <usize N>
struct FieldTypeTraits<FixedString<N>> {
    static constexpr FieldType kType = FieldType::String;
};

// Field attributes, passed as extra arguments to VT_FIELD.
struct Range {
    f32 min;
    f32 max;
    constexpr Range(f32 minimum, f32 maximum) : min(minimum), max(maximum) {}
};
struct Hidden {};
struct ReadOnly {};
struct Color {};
// VT_FIELD(type, vt::EnumNames("Directional\0Point\0Spot\0"))
struct EnumNames {
    const char* names;
    constexpr explicit EnumNames(const char* list) : names(list) {}
};
struct AssetRef {
    AssetKind kind;
    constexpr explicit AssetRef(AssetKind assetKind) : kind(assetKind) {}
};

namespace detail {
inline void ApplyAttribute(FieldAttributes& a, Range r) {
    a.hasRange = true;
    a.rangeMin = r.min;
    a.rangeMax = r.max;
}
inline void ApplyAttribute(FieldAttributes& a, Hidden) {
    a.hidden = true;
}
inline void ApplyAttribute(FieldAttributes& a, ReadOnly) {
    a.readOnly = true;
}
inline void ApplyAttribute(FieldAttributes& a, Color) {
    a.color = true;
}
inline void ApplyAttribute(FieldAttributes& a, EnumNames e) {
    a.enumNames = e.names;
}
inline void ApplyAttribute(FieldAttributes& a, AssetRef r) {
    a.asset = r.kind;
}
} // namespace detail

template <typename Member, typename... Attributes>
FieldInfo MakeField(std::string_view name, usize offset, Attributes... attributes) {
    static_assert(FieldTypeTraits<Member>::kType != FieldType::Unknown,
                  "unsupported field type: add a FieldTypeTraits specialization");
    FieldInfo info;
    info.name = name;
    info.type = FieldTypeTraits<Member>::kType;
    info.offset = static_cast<u32>(offset);
    info.size = static_cast<u32>(sizeof(Member));
    (detail::ApplyAttribute(info.attributes, attributes), ...);
    return info;
}

// Specialized by VT_COMPONENT for every component type.
template <typename T>
struct ComponentTraits;

template <typename T>
concept ReflectedComponent = requires {
    { ComponentTraits<T>::Name() } -> std::convertible_to<std::string_view>;
    { ComponentTraits<T>::Version() } -> std::convertible_to<u32>;
    { ComponentTraits<T>::Fields() } -> std::convertible_to<const std::vector<FieldInfo>&>;
};

} // namespace vt

// Declares a component and its reflected fields. Must be used at global namespace scope.
//   struct Spin { float speed = 1.0f; };
//   VT_COMPONENT(Spin, 1, VT_FIELD(speed, vt::Range(0.f, 10.f)));
#define VT_COMPONENT(Type, VersionNumber, ...)                                                                         \
    template <>                                                                                                        \
    struct vt::ComponentTraits<Type> {                                                                                 \
        using Self = Type;                                                                                             \
        static constexpr std::string_view Name() { return #Type; }                                                     \
        static constexpr ::vt::u32 Version() { return VersionNumber; }                                                 \
        static const std::vector<::vt::FieldInfo>& Fields() {                                                          \
            static const std::vector<::vt::FieldInfo> fields{__VA_ARGS__};                                             \
            return fields;                                                                                             \
        }                                                                                                              \
    }

#define VT_FIELD(member, ...)                                                                                          \
    ::vt::MakeField<decltype(Self::member)>(#member, offsetof(Self, member) __VA_OPT__(, ) __VA_ARGS__)
