#include "input/InputState.h"

namespace vt {

void InputState::SetKey(u32 key, bool down) {
    if (key >= kInputKeys || m_keysDown.test(key) == down) {
        return; // unknown, or a key repeat
    }
    m_keysDown.set(key, down);
    (down ? m_keysPressed : m_keysReleased).set(key);
}

void InputState::SetMouseButton(InputMouseButton button, bool down) {
    const u32 i = Index(button);
    if (m_buttonsDown[i] == down) {
        return;
    }
    m_buttonsDown[i] = down;
    (down ? m_buttonsPressed : m_buttonsReleased)[i] = true;
}

void InputState::SetMousePosition(glm::vec2 position, bool inside) {
    m_position = position;
    m_inside = inside;
}

void InputState::AddMouseDelta(glm::vec2 delta) {
    m_delta += delta;
}

void InputState::AddWheel(glm::vec2 notches) {
    m_wheel += notches;
}

void InputState::Clear() {
    for (u32 key = 0; key < kInputKeys; ++key) {
        if (m_keysDown.test(key)) {
            SetKey(key, false);
        }
    }
    for (u32 i = 0; i < kInputMouseButtons; ++i) {
        SetMouseButton(static_cast<InputMouseButton>(i), false);
    }
}

void InputState::EndFrame() {
    m_keysPressed.reset();
    m_keysReleased.reset();
    m_buttonsPressed = {};
    m_buttonsReleased = {};
    m_delta = glm::vec2(0.0f);
    m_wheel = glm::vec2(0.0f);
}

} // namespace vt
