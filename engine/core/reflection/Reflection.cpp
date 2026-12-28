#include "core/reflection/Reflection.h"

namespace vt {

std::string_view ToString(FieldType type) {
    switch (type) {
    case FieldType::Unknown:
        return "Unknown";
    case FieldType::Bool:
        return "Bool";
    case FieldType::I32:
        return "I32";
    case FieldType::U32:
        return "U32";
    case FieldType::F32:
        return "F32";
    case FieldType::F64:
        return "F64";
    case FieldType::Vec2:
        return "Vec2";
    case FieldType::Vec3:
        return "Vec3";
    case FieldType::Vec4:
        return "Vec4";
    case FieldType::Quat:
        return "Quat";
    case FieldType::Mat4:
        return "Mat4";
    case FieldType::Entity:
        return "Entity";
    case FieldType::String:
        return "String";
    }
    return "Unknown";
}

} // namespace vt
