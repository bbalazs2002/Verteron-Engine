#include "serialization/FieldSerializer.h"

#include <algorithm>
#include <cstring>

#include <glm/gtc/type_ptr.hpp>

#include "ecs/ComponentRegistry.h"
#include "ecs/Entity.h"

namespace vt {

namespace {

template <typename T>
T Load(const void* object, u32 offset) {
    T value;
    std::memcpy(&value, static_cast<const u8*>(object) + offset, sizeof(T));
    return value;
}

template <typename T>
void Store(void* object, u32 offset, const T& value) {
    std::memcpy(static_cast<u8*>(object) + offset, &value, sizeof(T));
}

JsonValue FloatArray(const f32* values, usize count) {
    JsonValue array = JsonValue::MakeArray();
    for (usize i = 0; i < count; ++i) {
        array.Append(values[i]);
    }
    return array;
}

bool ReadFloatArray(const JsonValue& json, f32* out, usize count) {
    const auto& array = json.AsArray();
    if (!json.IsArray() || array.size() != count) {
        return false;
    }
    for (usize i = 0; i < count; ++i) {
        if (!array[i].IsNumber()) {
            return false;
        }
        out[i] = static_cast<f32>(array[i].AsNumber());
    }
    return true;
}

bool IsIntegral(f64 value, f64 minimum, f64 maximum) {
    return value >= minimum && value <= maximum && static_cast<f64>(static_cast<i64>(value)) == value;
}

JsonValue SerializeField(const FieldInfo& field, const void* object) {
    switch (field.type) {
    case FieldType::Bool:
        return Load<bool>(object, field.offset);
    case FieldType::I32:
        return Load<i32>(object, field.offset);
    case FieldType::U32:
        return Load<u32>(object, field.offset);
    case FieldType::F32:
        return Load<f32>(object, field.offset);
    case FieldType::F64:
        return Load<f64>(object, field.offset);
    case FieldType::Vec2: {
        const auto v = Load<glm::vec2>(object, field.offset);
        return FloatArray(glm::value_ptr(v), 2);
    }
    case FieldType::Vec3: {
        const auto v = Load<glm::vec3>(object, field.offset);
        return FloatArray(glm::value_ptr(v), 3);
    }
    case FieldType::Vec4: {
        const auto v = Load<glm::vec4>(object, field.offset);
        return FloatArray(glm::value_ptr(v), 4);
    }
    case FieldType::Quat: { // [x, y, z, w]
        const auto q = Load<glm::quat>(object, field.offset);
        const f32 values[4] = {q.x, q.y, q.z, q.w};
        return FloatArray(values, 4);
    }
    case FieldType::Mat4: { // column-major, 16 numbers
        const auto m = Load<glm::mat4>(object, field.offset);
        return FloatArray(glm::value_ptr(m), 16);
    }
    case FieldType::Entity: {
        const auto e = Load<Entity>(object, field.offset);
        if (e == kNullEntity) {
            return nullptr;
        }
        JsonValue pair = JsonValue::MakeArray();
        pair.Append(e.index);
        pair.Append(e.generation);
        return pair;
    }
    case FieldType::String: // FixedString<N>: N == field.size
        return std::string_view(static_cast<const char*>(object) + field.offset,
                                ::strnlen(static_cast<const char*>(object) + field.offset, field.size));
    case FieldType::Unknown:
        break;
    }
    return nullptr;
}

bool DeserializeField(const FieldInfo& field, const JsonValue& json, void* object) {
    switch (field.type) {
    case FieldType::Bool:
        if (!json.IsBool()) {
            return false;
        }
        Store(object, field.offset, json.AsBool());
        return true;
    case FieldType::I32:
        if (!json.IsNumber() || !IsIntegral(json.AsNumber(), -2147483648.0, 2147483647.0)) {
            return false;
        }
        Store(object, field.offset, static_cast<i32>(json.AsNumber()));
        return true;
    case FieldType::U32:
        if (!json.IsNumber() || !IsIntegral(json.AsNumber(), 0.0, 4294967295.0)) {
            return false;
        }
        Store(object, field.offset, static_cast<u32>(json.AsNumber()));
        return true;
    case FieldType::F32:
        if (!json.IsNumber()) {
            return false;
        }
        Store(object, field.offset, static_cast<f32>(json.AsNumber()));
        return true;
    case FieldType::F64:
        if (!json.IsNumber()) {
            return false;
        }
        Store(object, field.offset, json.AsNumber());
        return true;
    case FieldType::Vec2: {
        glm::vec2 v;
        if (!ReadFloatArray(json, glm::value_ptr(v), 2)) {
            return false;
        }
        Store(object, field.offset, v);
        return true;
    }
    case FieldType::Vec3: {
        glm::vec3 v;
        if (!ReadFloatArray(json, glm::value_ptr(v), 3)) {
            return false;
        }
        Store(object, field.offset, v);
        return true;
    }
    case FieldType::Vec4: {
        glm::vec4 v;
        if (!ReadFloatArray(json, glm::value_ptr(v), 4)) {
            return false;
        }
        Store(object, field.offset, v);
        return true;
    }
    case FieldType::Quat: {
        f32 values[4];
        if (!ReadFloatArray(json, values, 4)) {
            return false;
        }
        Store(object, field.offset, glm::quat(values[3], values[0], values[1], values[2]));
        return true;
    }
    case FieldType::Mat4: {
        glm::mat4 m;
        if (!ReadFloatArray(json, glm::value_ptr(m), 16)) {
            return false;
        }
        Store(object, field.offset, m);
        return true;
    }
    case FieldType::Entity: {
        if (json.IsNull()) {
            Store(object, field.offset, kNullEntity);
            return true;
        }
        const auto& pair = json.AsArray();
        if (pair.size() != 2 || !pair[0].IsNumber() || !pair[1].IsNumber() ||
            !IsIntegral(pair[0].AsNumber(), 0.0, 4294967295.0) || !IsIntegral(pair[1].AsNumber(), 0.0, 4294967295.0)) {
            return false;
        }
        Store(object, field.offset,
              Entity{static_cast<u32>(pair[0].AsNumber()), static_cast<u32>(pair[1].AsNumber())});
        return true;
    }
    case FieldType::String: {
        if (!json.IsString()) {
            return false;
        }
        const std::string& text = json.AsString();
        char* destination = static_cast<char*>(object) + field.offset;
        usize length = std::min<usize>(text.size(), field.size - 1);
        while (length > 0 && length < text.size() && (static_cast<u8>(text[length]) & 0xC0) == 0x80) {
            --length;
        }
        std::memcpy(destination, text.data(), length);
        std::memset(destination + length, 0, field.size - length);
        return true;
    }
    case FieldType::Unknown:
        break;
    }
    return false;
}

} // namespace

JsonValue SerializeFields(std::span<const FieldInfo> fields, const void* object) {
    JsonValue json = JsonValue::MakeObject();
    for (const FieldInfo& field : fields) {
        json.Set(field.name, SerializeField(field, object));
    }
    return json;
}

usize DeserializeFields(std::span<const FieldInfo> fields, const JsonValue& json, void* object,
                        std::vector<std::string>* warnings) {
    auto warn = [warnings](std::string message) {
        if (warnings != nullptr) {
            warnings->push_back(std::move(message));
        }
    };
    if (!json.IsObject()) {
        warn("expected an object of fields");
        return 0;
    }
    usize read = 0;
    for (const auto& [name, value] : json.AsObject()) {
        const FieldInfo* field = nullptr;
        for (const FieldInfo& candidate : fields) {
            if (candidate.name == name) {
                field = &candidate;
                break;
            }
        }
        if (field == nullptr) {
            warn("unknown field '" + name + "' ignored");
            continue;
        }
        if (DeserializeField(*field, value, object)) {
            ++read;
        } else {
            warn("field '" + name + "' has an incompatible value for type " + std::string(ToString(field->type)) +
                 "; default kept");
        }
    }
    return read;
}

JsonValue SerializeComponent(const ComponentInfo& info, const void* component) {
    JsonValue json = JsonValue::MakeObject();
    json.Set("type", info.name);
    json.Set("version", info.version);
    json.Set("fields", SerializeFields(info.fields, component));
    return json;
}

bool DeserializeComponent(const ComponentInfo& info, const JsonValue& json, void* component,
                          std::vector<std::string>* warnings) {
    const JsonValue* type = json.Find("type");
    if (type == nullptr || type->AsString() != info.name) {
        if (warnings != nullptr) {
            warnings->push_back("component type mismatch: expected '" + info.name + "'");
        }
        return false;
    }
    info.Construct(component);
    const JsonValue* version = json.Find("version");
    if (warnings != nullptr && (version == nullptr || version->AsNumber(-1) != info.version)) {
        warnings->push_back("component '" + info.name + "' was saved with version " +
                            (version != nullptr ? WriteJson(*version, {false}) : std::string("?")) +
                            ", current version is " + std::to_string(info.version) + "; fields matched by name");
    }
    if (const JsonValue* fields = json.Find("fields")) {
        DeserializeFields(info.fields, *fields, component, warnings);
    }
    return true;
}

} // namespace vt
