#include "core/serialization/Json.h"

#include <charconv>
#include <cmath>
#include <cstdio>

namespace vt {

namespace {

const std::string kEmptyString;
const JsonValue::Array kEmptyArray;
const JsonValue::Object kEmptyObject;

} // namespace

bool JsonValue::AsBool(bool fallback) const {
    return IsBool() ? std::get<bool>(m_value) : fallback;
}
f64 JsonValue::AsNumber(f64 fallback) const {
    return IsNumber() ? std::get<f64>(m_value) : fallback;
}
const std::string& JsonValue::AsString() const {
    return IsString() ? std::get<std::string>(m_value) : kEmptyString;
}
const JsonValue::Array& JsonValue::AsArray() const {
    return IsArray() ? std::get<Array>(m_value) : kEmptyArray;
}
const JsonValue::Object& JsonValue::AsObject() const {
    return IsObject() ? std::get<Object>(m_value) : kEmptyObject;
}
JsonValue::Array& JsonValue::MutableArray() {
    if (!IsArray()) {
        m_value = Array{};
    }
    return std::get<Array>(m_value);
}
JsonValue::Object& JsonValue::MutableObject() {
    if (!IsObject()) {
        m_value = Object{};
    }
    return std::get<Object>(m_value);
}

const JsonValue* JsonValue::Find(std::string_view key) const {
    for (const auto& [name, value] : AsObject()) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

JsonValue& JsonValue::Set(std::string_view key, JsonValue value) {
    Object& object = MutableObject();
    for (auto& [name, existing] : object) {
        if (name == key) {
            existing = std::move(value);
            return existing;
        }
    }
    object.emplace_back(std::string(key), std::move(value));
    return object.back().second;
}

JsonValue& JsonValue::Append(JsonValue value) {
    Array& array = MutableArray();
    array.push_back(std::move(value));
    return array.back();
}

// ------------------------------------------------------------------------------------------ Writer

namespace {

void WriteString(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c));
                out += buffer;
            } else {
                out += c; // UTF-8 passes through unchanged
            }
        }
    }
    out += '"';
}

void WriteNumber(std::string& out, f64 value) {
    if (!std::isfinite(value)) {
        out += "null"; // JSON has no NaN/Infinity
        return;
    }
    char buffer[32];
    // Shortest representation that round-trips exactly.
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    out.append(buffer, result.ptr);
}

void WriteValue(std::string& out, const JsonValue& value, const JsonWriteOptions& options, u32 depth) {
    auto newline = [&](u32 level) {
        if (options.pretty) {
            out += '\n';
            out.append(static_cast<usize>(level) * options.indent, ' ');
        }
    };
    switch (value.GetKind()) {
    case JsonValue::Kind::Null:
        out += "null";
        break;
    case JsonValue::Kind::Bool:
        out += value.AsBool() ? "true" : "false";
        break;
    case JsonValue::Kind::Number:
        WriteNumber(out, value.AsNumber());
        break;
    case JsonValue::Kind::String:
        WriteString(out, value.AsString());
        break;
    case JsonValue::Kind::Array: {
        const auto& array = value.AsArray();
        if (array.empty()) {
            out += "[]";
            break;
        }
        // Short arrays of numbers (vectors, matrices rows) stay on one line.
        bool scalar = array.size() <= 16;
        for (const JsonValue& item : array) {
            scalar = scalar && (item.IsNumber() || item.IsBool() || item.IsNull());
        }
        out += '[';
        for (usize i = 0; i < array.size(); ++i) {
            if (i > 0) {
                out += scalar && options.pretty ? ", " : ",";
            }
            if (!scalar) {
                newline(depth + 1);
            }
            WriteValue(out, array[i], options, depth + 1);
        }
        if (!scalar) {
            newline(depth);
        }
        out += ']';
        break;
    }
    case JsonValue::Kind::Object: {
        const auto& object = value.AsObject();
        if (object.empty()) {
            out += "{}";
            break;
        }
        out += '{';
        for (usize i = 0; i < object.size(); ++i) {
            if (i > 0) {
                out += ',';
            }
            newline(depth + 1);
            WriteString(out, object[i].first);
            out += options.pretty ? ": " : ":";
            WriteValue(out, object[i].second, options, depth + 1);
        }
        newline(depth);
        out += '}';
        break;
    }
    }
}

// ------------------------------------------------------------------------------------------ Parser

class Parser {
public:
    Parser(std::string_view text, std::string& error, u32 maxDepth)
        : m_text(text), m_error(error), m_maxDepth(maxDepth) {}

    bool ParseDocument(JsonValue& out) {
        SkipWhitespace();
        if (!ParseValue(out, 0)) {
            return false;
        }
        SkipWhitespace();
        if (m_position != m_text.size()) {
            return Fail("unexpected characters after the JSON value");
        }
        return true;
    }

private:
    bool Fail(const char* message) {
        u32 line = 1;
        u32 column = 1;
        for (usize i = 0; i < m_position && i < m_text.size(); ++i) {
            if (m_text[i] == '\n') {
                ++line;
                column = 1;
            } else {
                ++column;
            }
        }
        m_error = std::string(message) + " (line " + std::to_string(line) + ", column " + std::to_string(column) + ")";
        return false;
    }

    void SkipWhitespace() {
        while (m_position < m_text.size()) {
            const char c = m_text[m_position];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
                break;
            }
            ++m_position;
        }
    }

    bool Consume(std::string_view literal) {
        if (m_text.substr(m_position, literal.size()) == literal) {
            m_position += literal.size();
            return true;
        }
        return false;
    }

    bool ParseValue(JsonValue& out, u32 depth) {
        if (depth > m_maxDepth) {
            return Fail("nesting is too deep");
        }
        if (m_position >= m_text.size()) {
            return Fail("unexpected end of input");
        }
        const char c = m_text[m_position];
        if (c == '{') {
            return ParseObject(out, depth);
        }
        if (c == '[') {
            return ParseArray(out, depth);
        }
        if (c == '"') {
            std::string text;
            if (!ParseString(text)) {
                return false;
            }
            out = JsonValue(std::move(text));
            return true;
        }
        if (Consume("true")) {
            out = JsonValue(true);
            return true;
        }
        if (Consume("false")) {
            out = JsonValue(false);
            return true;
        }
        if (Consume("null")) {
            out = JsonValue(nullptr);
            return true;
        }
        return ParseNumber(out);
    }

    bool ParseNumber(JsonValue& out) {
        const usize start = m_position;
        if (m_position < m_text.size() && m_text[m_position] == '-') {
            ++m_position;
        }
        auto digits = [this] {
            const usize from = m_position;
            while (m_position < m_text.size() && m_text[m_position] >= '0' && m_text[m_position] <= '9') {
                ++m_position;
            }
            return m_position - from;
        };
        const usize integerStart = m_position;
        const usize integerDigits = digits();
        if (integerDigits == 0 || (integerDigits > 1 && m_text[integerStart] == '0')) {
            m_position = start;
            return Fail("invalid value");
        }
        if (m_position < m_text.size() && m_text[m_position] == '.') {
            ++m_position;
            if (digits() == 0) {
                return Fail("invalid number");
            }
        }
        if (m_position < m_text.size() && (m_text[m_position] == 'e' || m_text[m_position] == 'E')) {
            ++m_position;
            if (m_position < m_text.size() && (m_text[m_position] == '+' || m_text[m_position] == '-')) {
                ++m_position;
            }
            if (digits() == 0) {
                return Fail("invalid number");
            }
        }
        f64 value = 0.0;
        const auto result = std::from_chars(m_text.data() + start, m_text.data() + m_position, value);
        if (result.ec != std::errc() || !std::isfinite(value)) {
            return Fail("number out of range");
        }
        out = JsonValue(value);
        return true;
    }

    static void AppendUtf8(std::string& out, u32 codePoint) {
        if (codePoint < 0x80) {
            out += static_cast<char>(codePoint);
        } else if (codePoint < 0x800) {
            out += static_cast<char>(0xC0 | (codePoint >> 6));
            out += static_cast<char>(0x80 | (codePoint & 0x3F));
        } else if (codePoint < 0x10000) {
            out += static_cast<char>(0xE0 | (codePoint >> 12));
            out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (codePoint & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (codePoint >> 18));
            out += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (codePoint & 0x3F));
        }
    }

    bool ParseHex4(u32& value) {
        if (m_text.size() - m_position < 4) {
            return Fail("invalid \\u escape");
        }
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_text[m_position++];
            value <<= 4;
            if (c >= '0' && c <= '9') {
                value |= static_cast<u32>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value |= static_cast<u32>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value |= static_cast<u32>(c - 'A' + 10);
            } else {
                return Fail("invalid \\u escape");
            }
        }
        return true;
    }

    bool ParseString(std::string& out) {
        ++m_position; // opening quote
        while (true) {
            if (m_position >= m_text.size()) {
                return Fail("unterminated string");
            }
            const char c = m_text[m_position++];
            if (c == '"') {
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                return Fail("control character in string");
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (m_position >= m_text.size()) {
                return Fail("unterminated string");
            }
            const char escape = m_text[m_position++];
            switch (escape) {
            case '"':
                out += '"';
                break;
            case '\\':
                out += '\\';
                break;
            case '/':
                out += '/';
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                u32 codePoint = 0;
                if (!ParseHex4(codePoint)) {
                    return false;
                }
                if (codePoint >= 0xD800 && codePoint <= 0xDBFF) { // surrogate pair
                    u32 low = 0;
                    if (!Consume("\\u") || !ParseHex4(low) || low < 0xDC00 || low > 0xDFFF) {
                        return Fail("invalid surrogate pair");
                    }
                    codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
                    return Fail("invalid surrogate pair");
                }
                AppendUtf8(out, codePoint);
                break;
            }
            default:
                return Fail("invalid escape sequence");
            }
        }
    }

    bool ParseArray(JsonValue& out, u32 depth) {
        ++m_position;
        JsonValue::Array array;
        SkipWhitespace();
        if (Consume("]")) {
            out = JsonValue(std::move(array));
            return true;
        }
        while (true) {
            SkipWhitespace();
            JsonValue item;
            if (!ParseValue(item, depth + 1)) {
                return false;
            }
            array.push_back(std::move(item));
            SkipWhitespace();
            if (Consume("]")) {
                break;
            }
            if (!Consume(",")) {
                return Fail("expected ',' or ']'");
            }
        }
        out = JsonValue(std::move(array));
        return true;
    }

    bool ParseObject(JsonValue& out, u32 depth) {
        ++m_position;
        JsonValue object = JsonValue::MakeObject();
        SkipWhitespace();
        if (Consume("}")) {
            out = std::move(object);
            return true;
        }
        while (true) {
            SkipWhitespace();
            if (m_position >= m_text.size() || m_text[m_position] != '"') {
                return Fail("expected a string key");
            }
            std::string key;
            if (!ParseString(key)) {
                return false;
            }
            SkipWhitespace();
            if (!Consume(":")) {
                return Fail("expected ':'");
            }
            SkipWhitespace();
            JsonValue value;
            if (!ParseValue(value, depth + 1)) {
                return false;
            }
            if (object.Find(key) != nullptr) {
                return Fail("duplicate key");
            }
            object.MutableObject().emplace_back(std::move(key), std::move(value));
            SkipWhitespace();
            if (Consume("}")) {
                break;
            }
            if (!Consume(",")) {
                return Fail("expected ',' or '}'");
            }
        }
        out = std::move(object);
        return true;
    }

    std::string_view m_text;
    std::string& m_error;
    u32 m_maxDepth;
    usize m_position = 0;
};

} // namespace

std::string WriteJson(const JsonValue& value, const JsonWriteOptions& options) {
    std::string out;
    WriteValue(out, value, options, 0);
    if (options.pretty) {
        out += '\n';
    }
    return out;
}

bool ParseJson(std::string_view text, JsonValue& out, std::string& error, u32 maxDepth) {
    Parser parser(text, error, maxDepth);
    JsonValue result;
    if (!parser.ParseDocument(result)) {
        return false;
    }
    out = std::move(result);
    return true;
}

} // namespace vt
