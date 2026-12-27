#pragma once

// Field-level reflection for components. It drives the editor inspector, serialization, hot-reload
// state transfer and data migration. Register a type with VT_COMPONENT (see ecs/Component.h).

#include <concepts>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/Base.h"

namespace vt {

enum class FieldType : u8 { Unknown, Bool, I32, U32, F32, F64, Vec2, Vec3, Vec4, Quat, Mat4, Entity };

std::string_view ToString(FieldType type);

struct FieldAttributes {
    bool hasRange = false;
    f32 rangeMin = 0.0f;
    f32 rangeMax = 0.0f;
    bool hidden = false;   // not shown in the inspector
    bool readOnly = false; // shown but not editable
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

// Field attributes, passed as extra arguments to VT_FIELD.
struct Range {
    f32 min;
    f32 max;
    constexpr Range(f32 minimum, f32 maximum) : min(minimum), max(maximum) {}
};
struct Hidden {};
struct ReadOnly {};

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
