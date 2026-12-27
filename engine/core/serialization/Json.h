#pragma once

// Small JSON document model, parser and writer (RFC 8259) for editor-time data: project files, scenes,
// .meta files. Objects keep their key order so that written files are stable and diff well in git.
// Numbers are stored as double (exact for every 32-bit integer component field).

#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/Base.h"

namespace vt {

class JsonValue {
public:
    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;

    enum class Kind : u8 { Null, Bool, Number, String, Array, Object };

    JsonValue() = default;
    JsonValue(std::nullptr_t) {}
    JsonValue(bool value) : m_value(value) {}
    JsonValue(f64 value) : m_value(value) {}
    JsonValue(i32 value) : m_value(static_cast<f64>(value)) {}
    JsonValue(u32 value) : m_value(static_cast<f64>(value)) {}
    JsonValue(i64 value) : m_value(static_cast<f64>(value)) {}
    JsonValue(u64 value) : m_value(static_cast<f64>(value)) {}
    JsonValue(f32 value) : m_value(static_cast<f64>(value)) {}
    JsonValue(const char* value) : m_value(std::string(value)) {}
    JsonValue(std::string value) : m_value(std::move(value)) {}
    JsonValue(std::string_view value) : m_value(std::string(value)) {}
    JsonValue(Array value) : m_value(std::move(value)) {}
    JsonValue(Object value) : m_value(std::move(value)) {}

    static JsonValue MakeArray() { return JsonValue(Array{}); }
    static JsonValue MakeObject() { return JsonValue(Object{}); }

    Kind GetKind() const { return static_cast<Kind>(m_value.index()); }
    bool IsNull() const { return GetKind() == Kind::Null; }
    bool IsBool() const { return GetKind() == Kind::Bool; }
    bool IsNumber() const { return GetKind() == Kind::Number; }
    bool IsString() const { return GetKind() == Kind::String; }
    bool IsArray() const { return GetKind() == Kind::Array; }
    bool IsObject() const { return GetKind() == Kind::Object; }

    // Typed accessors; return the fallback if the value has another kind.
    bool AsBool(bool fallback = false) const;
    f64 AsNumber(f64 fallback = 0.0) const;
    const std::string& AsString() const; // empty string if not a string
    const Array& AsArray() const;        // empty array if not an array
    const Object& AsObject() const;      // empty object if not an object
    Array& MutableArray();               // converts to an empty array if needed
    Object& MutableObject();             // converts to an empty object if needed

    // Object helpers.
    const JsonValue* Find(std::string_view key) const;
    JsonValue& Set(std::string_view key, JsonValue value); // replaces or appends; keeps order
    // Array helper.
    JsonValue& Append(JsonValue value);

    bool operator==(const JsonValue& other) const = default;

private:
    std::variant<std::nullptr_t, bool, f64, std::string, Array, Object> m_value;
};

struct JsonWriteOptions {
    bool pretty = true;
    u32 indent = 2;
};

std::string WriteJson(const JsonValue& value, const JsonWriteOptions& options = {});

// Parses `text`. On failure returns false and sets `error` (with line and column).
// Nesting is limited to `maxDepth` to keep malicious input from exhausting the stack.
bool ParseJson(std::string_view text, JsonValue& out, std::string& error, u32 maxDepth = 128);

} // namespace vt
