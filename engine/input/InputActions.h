#pragma once

// Input actions (docs/Architecture.md 11.6). The project's input map (settings/input.vtinput, edited in the
// editor's Input panel, exported with the game) describes every action: its name, kind, description and bindings.
// Game code only asks for actions by name (registry.Action("Jump")). A button action is held while any of its
// bindings is; an axis action sums its bindings: keys and mouse buttons give their scale while held (e.g. D = +1,
// A = -1; clamped to -1..1), mouse axes give scale * movement.
//
//   settings/input.vtinput: {"format": "verteron.input", "version": 1, "actions": {
//       "Jump":   {"kind": "button", "description": "Jump up", "bindings": [{"input": "Space"}]},
//       "Move X": {"kind": "axis", "bindings": [{"input": "D"}, {"input": "A", "scale": -1}]}}}

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"
#include "core/serialization/Json.h"
#include "input/InputState.h"

namespace vt {

enum class InputSource : u32 { Key = 0, MouseButton = 1, MouseAxis = 2 };
enum class InputMouseAxis : u32 { X = 0, Y = 1, Wheel = 2 };
enum class InputActionKind : u32 { Button = 0, Axis = 1 };

struct InputBinding {
    InputSource source = InputSource::Key;
    u32 code = 0;     // key code, InputMouseButton or InputMouseAxis
    f32 scale = 1.0f; // axis actions: the value it contributes (keys, buttons) or the sensitivity (mouse axes)
    friend bool operator==(const InputBinding&, const InputBinding&) = default;
};

// One action of the input map (the name is its key in the map).
struct InputAction {
    InputActionKind kind = InputActionKind::Button;
    std::string description;
    std::vector<InputBinding> bindings; // may be empty: the action never fires
    friend bool operator==(const InputAction&, const InputAction&) = default;
};

struct InputActionValue {
    bool down = false;     // held (axis: non-zero)
    bool pressed = false;  // a binding went down since the previous frame
    bool released = false; // a binding went up since the previous frame
    f32 value = 0.0f;      // button: 0 or 1; axis: the sum
};

InputActionValue EvaluateAction(InputActionKind kind, std::span<const InputBinding> bindings, const InputState& state);

// "Space", "A", "F5", "Left", "Mouse Left", "Mouse X", "Wheel", ... (stable: the bindings file uses them).
std::string InputName(InputSource source, u32 code);
std::optional<InputBinding> ParseInputName(std::string_view name);

inline constexpr std::string_view kInputMapFormat = "verteron.input";
inline constexpr u32 kInputMapVersion = 1;
inline constexpr const char* kInputMapPath = "settings/input.vtinput";

// The project's input map: every action by name.
struct InputMap {
    std::map<std::string, InputAction, std::less<>> actions;

    const InputAction* Find(std::string_view name) const {
        const auto it = actions.find(name);
        return it != actions.end() ? &it->second : nullptr;
    }
    friend bool operator==(const InputMap&, const InputMap&) = default;
};

JsonValue SaveInputMap(const InputMap& map);
// Tolerant: unknown inputs and kinds are skipped with a warning. False (with `error`) if it is not an input map.
bool LoadInputMap(const JsonValue& json, InputMap& out, std::string& error, std::vector<std::string>* warnings = nullptr);

} // namespace vt
