#pragma once

// Platform-independent input and window events.

#include <variant>

#include "core/Base.h"

namespace vt {

enum class MouseButton : u8 { Left, Middle, Right, Other };

struct KeyEvent {
    u32 keyCode = 0; // DOM KeyboardEvent.keyCode-compatible code
    bool pressed = false;
    bool repeat = false;
    bool shift = false;
    bool control = false;
    bool alt = false;
    bool meta = false; // Cmd on macOS
};

struct MouseMoveEvent {
    f32 x = 0.0f; // canvas pixels
    f32 y = 0.0f;
    f32 deltaX = 0.0f;
    f32 deltaY = 0.0f;
};

struct MouseButtonEvent {
    MouseButton button = MouseButton::Left;
    bool pressed = false;
    f32 x = 0.0f;
    f32 y = 0.0f;
};

// In wheel notches (the platform normalizes pixel/line/page modes); positive = scroll right/down.
struct MouseWheelEvent {
    f32 deltaX = 0.0f;
    f32 deltaY = 0.0f;
};

// A typed character (Unicode code point), delivered after the key's KeyEvent.
struct TextInputEvent {
    u32 codepoint = 0;
};

// The page/window gained or lost the keyboard focus (on loss, keys held down are released).
struct FocusEvent {
    bool focused = true;
};

struct ResizeEvent {
    u32 width = 0; // drawing buffer pixels (CSS size * device pixel ratio)
    u32 height = 0;
};

using Event = std::variant<KeyEvent, MouseMoveEvent, MouseButtonEvent, MouseWheelEvent, ResizeEvent, TextInputEvent,
                           FocusEvent>;

} // namespace vt
