#pragma once

// Input actions (docs/Architecture.md 11.6): the game code declares named actions ("Jump", "Move") with default
// bindings; the project may rebind them (the editor's Input panel, settings/input.vtinput, exported with the
// game). A button action is held while any of its bindings is; an axis action sums its bindings: keys and mouse
// buttons give their scale while held (e.g. D = +1, A = -1; clamped to -1..1), mouse axes give scale * movement.
//
//   settings/input.vtinput: {"format": "verteron.input", "version": 1,
//                            "actions": {"Jump": [{"input": "Space"}], "Move X": [{"input": "D"},
//                                        {"input": "A", "scale": -1}]}}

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

struct InputAction {
    std::string name;
    InputActionKind kind = InputActionKind::Button;
    std::string description;
    std::vector<InputBinding> defaults; // as declared by the game code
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

inline constexpr std::string_view kInputBindingsFormat = "verteron.input";
inline constexpr u32 kInputBindingsVersion = 1;
inline constexpr const char* kInputBindingsPath = "settings/input.vtinput";

// The project's bindings: actions listed here use these instead of the game code's defaults (an empty list
// unbinds the action). Actions the game no longer declares are kept, so a rename in code loses nothing.
struct InputBindings {
    std::map<std::string, std::vector<InputBinding>, std::less<>> actions;

    // The bindings an action uses: the project's, else the declared defaults.
    std::span<const InputBinding> For(const InputAction& action) const;
    bool Overrides(std::string_view name) const { return actions.find(name) != actions.end(); }
    friend bool operator==(const InputBindings&, const InputBindings&) = default;
};

JsonValue SaveInputBindings(const InputBindings& bindings);
// Tolerant: unknown inputs are skipped with a warning. False (with `error`) if it is not a bindings file.
bool LoadInputBindings(const JsonValue& json, InputBindings& out, std::string& error,
                       std::vector<std::string>* warnings = nullptr);

} // namespace vt
