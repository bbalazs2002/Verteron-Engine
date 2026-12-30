#include "input/InputActions.h"

#include <algorithm>
#include <charconv>

#include "core/Format.h"

namespace vt {

namespace {

struct NamedKey {
    u32 code;
    std::string_view name;
};

constexpr NamedKey kKeys[] = {
    {8, "Backspace"},   {9, "Tab"},         {13, "Enter"},      {16, "Shift"},       {17, "Control"},
    {18, "Alt"},        {20, "Caps Lock"},  {27, "Escape"},     {32, "Space"},       {33, "Page Up"},
    {34, "Page Down"},  {35, "End"},        {36, "Home"},       {37, "Left"},        {38, "Up"},
    {39, "Right"},      {40, "Down"},       {45, "Insert"},     {46, "Delete"},      {106, "Numpad *"},
    {107, "Numpad +"},  {109, "Numpad -"},  {110, "Numpad ."},  {111, "Numpad /"},   {186, ";"},
    {187, "="},         {188, ","},         {189, "-"},         {190, "."},          {191, "/"},
    {192, "`"},         {219, "["},         {220, "\\"},        {221, "]"},          {222, "'"},
};

constexpr std::string_view kButtons[] = {"Mouse Left", "Mouse Right", "Mouse Middle"};
constexpr std::string_view kAxes[] = {"Mouse X", "Mouse Y", "Wheel"};

bool Active(const InputBinding& b, const InputState& state) {
    switch (b.source) {
    case InputSource::Key: return state.KeyDown(b.code);
    case InputSource::MouseButton: return b.code < kInputMouseButtons && state.MouseDown(static_cast<InputMouseButton>(b.code));
    case InputSource::MouseAxis: return false;
    }
    return false;
}

bool Pressed(const InputBinding& b, const InputState& state) {
    switch (b.source) {
    case InputSource::Key: return state.KeyPressed(b.code);
    case InputSource::MouseButton:
        return b.code < kInputMouseButtons && state.MousePressed(static_cast<InputMouseButton>(b.code));
    case InputSource::MouseAxis: return false;
    }
    return false;
}

bool Released(const InputBinding& b, const InputState& state) {
    switch (b.source) {
    case InputSource::Key: return state.KeyReleased(b.code);
    case InputSource::MouseButton:
        return b.code < kInputMouseButtons && state.MouseReleased(static_cast<InputMouseButton>(b.code));
    case InputSource::MouseAxis: return false;
    }
    return false;
}

f32 AxisMovement(u32 axis, const InputState& state) {
    switch (static_cast<InputMouseAxis>(axis)) {
    case InputMouseAxis::X: return state.MouseDelta().x;
    case InputMouseAxis::Y: return state.MouseDelta().y;
    case InputMouseAxis::Wheel: return state.Wheel().y;
    }
    return 0.0f;
}

} // namespace

InputActionValue EvaluateAction(InputActionKind kind, std::span<const InputBinding> bindings, const InputState& state) {
    InputActionValue out;
    f32 held = 0.0f;
    f32 movement = 0.0f;
    for (const InputBinding& b : bindings) {
        const bool active = Active(b, state);
        out.pressed = out.pressed || Pressed(b, state);
        out.released = out.released || Released(b, state);
        if (b.source == InputSource::MouseAxis) {
            movement += b.scale * AxisMovement(b.code, state);
        } else if (active) {
            out.down = true;
            held += b.scale;
        }
    }
    if (kind == InputActionKind::Button) {
        out.value = out.down ? 1.0f : 0.0f;
    } else {
        out.value = std::clamp(held, -1.0f, 1.0f) + movement;
        out.down = out.value != 0.0f;
    }
    return out;
}

std::string InputName(InputSource source, u32 code) {
    switch (source) {
    case InputSource::Key:
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) {
            return std::string(1, static_cast<char>(code));
        }
        if (code >= 112 && code <= 123) {
            return "F" + std::to_string(code - 111);
        }
        if (code >= 96 && code <= 105) {
            return "Numpad " + std::to_string(code - 96);
        }
        for (const NamedKey& key : kKeys) {
            if (key.code == code) {
                return std::string(key.name);
            }
        }
        return "Key " + std::to_string(code);
    case InputSource::MouseButton:
        return code < std::size(kButtons) ? std::string(kButtons[code]) : "Mouse " + std::to_string(code);
    case InputSource::MouseAxis:
        return code < std::size(kAxes) ? std::string(kAxes[code]) : "Axis " + std::to_string(code);
    }
    return {};
}

std::optional<InputBinding> ParseInputName(std::string_view name) {
    auto make = [](InputSource source, u32 code) { return std::optional<InputBinding>(InputBinding{source, code, 1.0f}); };
    if (name.size() == 1) {
        const char c = name[0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            return make(InputSource::Key, static_cast<u32>(c));
        }
    }
    auto number = [](std::string_view text, u32& out) {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
        return error == std::errc() && end == text.data() + text.size();
    };
    u32 n = 0;
    if (name.size() >= 2 && name[0] == 'F' && number(name.substr(1), n) && n >= 1 && n <= 12) {
        return make(InputSource::Key, 111 + n);
    }
    if (name.starts_with("Numpad ") && number(name.substr(7), n) && n <= 9) {
        return make(InputSource::Key, 96 + n);
    }
    if (name.starts_with("Key ") && number(name.substr(4), n) && n < kInputKeys) {
        return make(InputSource::Key, n);
    }
    for (const NamedKey& key : kKeys) {
        if (key.name == name) {
            return make(InputSource::Key, key.code);
        }
    }
    for (u32 i = 0; i < std::size(kButtons); ++i) {
        if (kButtons[i] == name) {
            return make(InputSource::MouseButton, i);
        }
    }
    for (u32 i = 0; i < std::size(kAxes); ++i) {
        if (kAxes[i] == name) {
            return make(InputSource::MouseAxis, i);
        }
    }
    return std::nullopt;
}

namespace {

JsonValue SaveBindings(const std::vector<InputBinding>& list) {
    JsonValue items = JsonValue::MakeArray();
    for (const InputBinding& b : list) {
        JsonValue item = JsonValue::MakeObject();
        item.Set("input", InputName(b.source, b.code));
        if (b.scale != 1.0f) {
            item.Set("scale", b.scale);
        }
        items.Append(std::move(item));
    }
    return items;
}

} // namespace

JsonValue SaveInputMap(const InputMap& map) {
    JsonValue actions = JsonValue::MakeObject();
    for (const auto& [name, action] : map.actions) {
        JsonValue item = JsonValue::MakeObject();
        item.Set("kind", action.kind == InputActionKind::Axis ? "axis" : "button");
        if (!action.description.empty()) {
            item.Set("description", action.description);
        }
        item.Set("bindings", SaveBindings(action.bindings));
        actions.Set(name, std::move(item));
    }
    JsonValue json = JsonValue::MakeObject();
    json.Set("format", kInputMapFormat);
    json.Set("version", kInputMapVersion);
    json.Set("actions", std::move(actions));
    return json;
}

bool LoadInputMap(const JsonValue& json, InputMap& out, std::string& error, std::vector<std::string>* warnings) {
    auto warn = [warnings](std::string text) {
        if (warnings != nullptr) {
            warnings->push_back(std::move(text));
        }
    };
    const JsonValue* format = json.Find("format");
    if (format == nullptr || format->AsString() != kInputMapFormat) {
        error = "not a Verteron input map";
        return false;
    }
    const u32 version = static_cast<u32>(json.Find("version") ? json.Find("version")->AsNumber() : 0.0);
    if (version == 0 || version > kInputMapVersion) {
        error = Format("unsupported format version {} (this engine reads version {})", version, kInputMapVersion);
        return false;
    }
    InputMap map;
    const JsonValue* actions = json.Find("actions");
    if (actions != nullptr && actions->IsObject()) {
        for (const auto& [name, item] : actions->AsObject()) {
            if (name.empty() || !item.IsObject()) {
                warn("an action without a name or description (skipped)");
                continue;
            }
            InputAction action;
            const JsonValue* kind = item.Find("kind");
            const std::string kindText = kind != nullptr ? kind->AsString() : std::string("button");
            if (kindText == "axis") {
                action.kind = InputActionKind::Axis;
            } else if (kindText != "button") {
                warn(Format("action '{}': unknown kind '{}' (button)", name, kindText));
            }
            if (const JsonValue* description = item.Find("description")) {
                action.description = description->AsString();
            }
            if (const JsonValue* bindings = item.Find("bindings"); bindings != nullptr && bindings->IsArray()) {
                for (const JsonValue& binding : bindings->AsArray()) {
                    const JsonValue* input = binding.Find("input");
                    const std::optional<InputBinding> parsed = input ? ParseInputName(input->AsString()) : std::nullopt;
                    if (!parsed) {
                        warn(Format("action '{}': unknown input '{}' (skipped)", name, input ? input->AsString() : std::string()));
                        continue;
                    }
                    InputBinding b = *parsed;
                    if (const JsonValue* scale = binding.Find("scale"); scale && scale->IsNumber()) {
                        b.scale = static_cast<f32>(scale->AsNumber());
                    }
                    action.bindings.push_back(b);
                }
            }
            map.actions[name] = std::move(action);
        }
    }
    out = std::move(map);
    return true;
}

} // namespace vt
