#pragma once

// Keyboard and mouse state of a running game (docs/Architecture.md 11.6): what is held, and what was pressed or
// released since the previous frame. The application feeds the platform's events in; the game reads it in its
// systems; EndFrame (after the game's systems) starts the next frame. A press and a release within one frame
// both count (Pressed and Released are true, Down is false), so no tap is lost.

#include <array>
#include <bitset>

#include <glm/glm.hpp>

#include "core/Base.h"

namespace vt {

enum class InputMouseButton : u8 { Left = 0, Right = 1, Middle = 2 };
inline constexpr u32 kInputMouseButtons = 3;
inline constexpr u32 kInputKeys = 256; // browser KeyboardEvent.keyCode values

class InputState {
public:
    // Events.
    void SetKey(u32 key, bool down);
    void SetMouseButton(InputMouseButton button, bool down);
    // Pointer position in the game's screen (pixels from the top left); `inside`: over the game's screen.
    void SetMousePosition(glm::vec2 position, bool inside);
    void AddMouseDelta(glm::vec2 delta); // pixels moved (also while the pointer is locked)
    void AddWheel(glm::vec2 notches);    // positive y = scrolled down / towards the user
    // Everything released (focus lost, the game stopped).
    void Clear();
    // After the game's systems: pressed/released flags, delta and wheel start over.
    void EndFrame();

    // Queries.
    bool KeyDown(u32 key) const { return key < kInputKeys && m_keysDown.test(key); }
    bool KeyPressed(u32 key) const { return key < kInputKeys && m_keysPressed.test(key); }
    bool KeyReleased(u32 key) const { return key < kInputKeys && m_keysReleased.test(key); }
    bool MouseDown(InputMouseButton b) const { return m_buttonsDown[Index(b)]; }
    bool MousePressed(InputMouseButton b) const { return m_buttonsPressed[Index(b)]; }
    bool MouseReleased(InputMouseButton b) const { return m_buttonsReleased[Index(b)]; }
    glm::vec2 MousePosition() const { return m_position; }
    bool MouseInside() const { return m_inside; }
    glm::vec2 MouseDelta() const { return m_delta; }
    glm::vec2 Wheel() const { return m_wheel; }

private:
    static u32 Index(InputMouseButton b) { return static_cast<u32>(b) < kInputMouseButtons ? static_cast<u32>(b) : 0u; }

    std::bitset<kInputKeys> m_keysDown;
    std::bitset<kInputKeys> m_keysPressed;
    std::bitset<kInputKeys> m_keysReleased;
    std::array<bool, kInputMouseButtons> m_buttonsDown{};
    std::array<bool, kInputMouseButtons> m_buttonsPressed{};
    std::array<bool, kInputMouseButtons> m_buttonsReleased{};
    glm::vec2 m_position{0.0f};
    bool m_inside = false;
    glm::vec2 m_delta{0.0f};
    glm::vec2 m_wheel{0.0f};
};

} // namespace vt
