#pragma once

// The editor's viewport camera (independent of any camera in the scene): look around with the right mouse
// button, move with WASD/QE, orbit with Alt + left button, pan with the middle button or Shift + right
// button, dolly with the wheel, frame a target with F. Pure math, so it is unit-tested natively.

#include <glm/glm.hpp>

#include "core/Base.h"

namespace vt::editor {

class EditorCamera {
public:
    EditorCamera();

    // Places the camera at `eye` looking at `target`; the target becomes the orbit pivot.
    void LookAt(glm::vec3 eye, glm::vec3 target);
    // Mouse deltas in pixels; `viewportHeight` scales panning to world units at the pivot distance.
    // Turns the view (mouse deltas in pixels).
    void Look(glm::vec2 mouseDelta);
    // Moves at the fly speed. `move`: x = right, y = up, z = forward (each -1..1).
    // horizontal = true (world space): forward/right stay in the ground plane and up is the world's +Y;
    // false (local space): the camera's own axes.
    void Move(glm::vec3 move, bool horizontal, f32 deltaSeconds);
    void Orbit(glm::vec2 mouseDelta);
    // Pan and Dolly follow the speed setting too (Shift + wheel): at the default speed a pan keeps the
    // pivot under the cursor and a wheel notch moves 15 % of the way to the pivot; a faster speed moves
    // proportionally further (SpeedScale).
    void Pan(glm::vec2 mouseDelta, f32 viewportHeight);
    void Dolly(f32 wheelNotches);
    // Moves so that a sphere (center, radius) fills the view, keeping the direction.
    void Frame(glm::vec3 center, f32 radius);
    // Changes the fly speed (wheel while flying).
    void AdjustSpeed(f32 wheelNotches);

    glm::mat4 View() const;
    glm::mat4 Projection(f32 aspect) const;
    glm::vec3 Position() const { return m_position; }
    glm::vec3 Forward() const;
    glm::vec3 Pivot() const { return m_position + Forward() * m_distance; }
    f32 VerticalFovRadians() const { return m_fovY; }
    f32 Near() const { return m_near; }
    f32 Far() const { return m_far; }
    f32 Speed() const { return m_speed; }
    // The speed relative to the default (1 at the default speed).
    f32 SpeedScale() const { return m_speed / kDefaultSpeed; }
    static constexpr f32 kDefaultSpeed = 6.0f;
    // Incremented on every change (the viewport re-renders when it changes).
    u64 Revision() const { return m_revision; }

private:
    glm::vec3 Right() const;
    glm::vec3 Up() const;

    glm::vec3 m_position{0.0f, 9.0f, 14.0f};
    f32 m_yaw = 0.0f;   // radians, 0 = looking along -Z
    f32 m_pitch = 0.0f; // radians, positive = up
    f32 m_distance = 10.0f; // to the orbit pivot
    f32 m_fovY;
    f32 m_near = 0.1f;
    f32 m_far = 500.0f;
    f32 m_speed = kDefaultSpeed; // units per second
    u64 m_revision = 0;
};

} // namespace vt::editor
