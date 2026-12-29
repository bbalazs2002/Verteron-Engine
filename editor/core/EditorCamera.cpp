#include "core/EditorCamera.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace vt::editor {

namespace {
constexpr f32 kLookSensitivity = 0.0035f; // radians per pixel
constexpr f32 kPitchLimit = 1.55f;
} // namespace

EditorCamera::EditorCamera() : m_fovY(glm::radians(50.0f)) {
    LookAt({0.0f, 9.0f, 14.0f}, {0.0f, 0.0f, -1.5f});
}

glm::vec3 EditorCamera::Forward() const {
    return {-std::sin(m_yaw) * std::cos(m_pitch), std::sin(m_pitch), -std::cos(m_yaw) * std::cos(m_pitch)};
}

glm::vec3 EditorCamera::Right() const {
    return {std::cos(m_yaw), 0.0f, -std::sin(m_yaw)};
}

glm::vec3 EditorCamera::Up() const {
    return glm::cross(Right(), Forward());
}

void EditorCamera::LookAt(glm::vec3 eye, glm::vec3 target) {
    const glm::vec3 offset = target - eye;
    m_distance = std::max(glm::length(offset), 0.01f);
    const glm::vec3 direction = offset / m_distance;
    m_position = eye;
    m_pitch = std::asin(std::clamp(direction.y, -1.0f, 1.0f));
    m_yaw = std::atan2(-direction.x, -direction.z);
    ++m_revision;
}

void EditorCamera::Look(glm::vec2 mouseDelta) {
    if (mouseDelta.x == 0.0f && mouseDelta.y == 0.0f) {
        return;
    }
    m_yaw -= mouseDelta.x * kLookSensitivity;
    m_pitch = std::clamp(m_pitch - mouseDelta.y * kLookSensitivity, -kPitchLimit, kPitchLimit);
    ++m_revision;
}

void EditorCamera::Move(glm::vec3 move, bool horizontal, f32 deltaSeconds) {
    if (move == glm::vec3(0.0f)) {
        return;
    }
    glm::vec3 direction;
    if (horizontal) {
        // The yaw direction is defined even when looking straight down.
        const glm::vec3 forward(-std::sin(m_yaw), 0.0f, -std::cos(m_yaw));
        direction = Right() * move.x + glm::vec3(0, 1, 0) * move.y + forward * move.z;
    } else {
        direction = Right() * move.x + Up() * move.y + Forward() * move.z;
    }
    m_position += direction * (m_speed * deltaSeconds);
    ++m_revision;
}

void EditorCamera::Orbit(glm::vec2 mouseDelta) {
    const glm::vec3 pivot = Pivot();
    m_yaw -= mouseDelta.x * kLookSensitivity;
    m_pitch = std::clamp(m_pitch - mouseDelta.y * kLookSensitivity, -kPitchLimit, kPitchLimit);
    m_position = pivot - Forward() * m_distance;
    ++m_revision;
}

void EditorCamera::Pan(glm::vec2 mouseDelta, f32 viewportHeight) {
    // World units per pixel at the pivot distance.
    const f32 unitsPerPixel = 2.0f * m_distance * std::tan(m_fovY * 0.5f) / std::max(viewportHeight, 1.0f) * SpeedScale();
    m_position += (-Right() * mouseDelta.x + Up() * mouseDelta.y) * unitsPerPixel;
    ++m_revision;
}

void EditorCamera::Dolly(f32 wheelNotches) {
    // Moves towards the pivot by a fraction of the distance (never through it); the speed setting scales the
    // step (limited, so that one notch never jumps more than about half the way).
    const f32 factor = std::pow(0.85f, wheelNotches * std::clamp(SpeedScale(), 0.25f, 4.0f));
    const f32 distance = std::clamp(m_distance * factor, 0.05f, m_far * 0.5f);
    const glm::vec3 pivot = Pivot();
    m_distance = distance;
    m_position = pivot - Forward() * m_distance;
    ++m_revision;
}

void EditorCamera::Frame(glm::vec3 center, f32 radius) {
    const f32 r = std::max(radius, 0.05f);
    m_distance = r / std::sin(m_fovY * 0.5f) * 1.1f;
    m_position = center - Forward() * m_distance;
    ++m_revision;
}

void EditorCamera::AdjustSpeed(f32 wheelNotches) {
    m_speed = std::clamp(m_speed * std::pow(1.2f, -wheelNotches), 0.5f, 200.0f);
}

glm::mat4 EditorCamera::View() const {
    return glm::lookAt(m_position, m_position + Forward(), glm::vec3(0, 1, 0));
}

glm::mat4 EditorCamera::Projection(f32 aspect) const {
    return glm::perspective(m_fovY, std::max(aspect, 0.01f), m_near, m_far);
}

} // namespace vt::editor
