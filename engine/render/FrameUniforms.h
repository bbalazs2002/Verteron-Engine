#pragma once

// Per-frame constants; layout matches `struct Frame` in engine/shaders/scene/frame.wgsl.

#include <glm/glm.hpp>

#include "geometry/Frustum.h"

namespace vt {

// Viewport debug views (Architecture 7.6: the thesis' debug views become Viewport modes). Values match
// the DEBUG_* constants in engine/shaders/scene/frame.wgsl.
enum class RenderDebugMode : u32 {
    None = 0,
    ReliefSteps = 1,  // heat map of the ray-marching steps per pixel (relief materials)
    ReliefHeight = 2, // height at the relief hit point
    ReliefCone = 3,   // cone opening (tangent) at the hit point: narrow cones = slow stepping
    LightCount = 4,   // lights in the fragment's cluster (forward+)
    Normals = 5,      // world-space normals as colour (relief normals included)
    Unlit = 6,        // material colours with a flat ambient tint, no lights
    NoMaterials = 7,  // geometry only: plain grey, no materials, lights or shadows (cheapest view)
};
constexpr u32 kRenderDebugModeCount = 8;

// Views that show lit HDR radiance (they keep the tone curve).
constexpr bool IsLitDebugMode(RenderDebugMode mode) {
    return mode == RenderDebugMode::None;
}
// What a view needs from the frame: the renderer skips the light clustering and the shadow work (setup,
// shadow-view culling, shadow tiles) for views that do not show them.
constexpr bool DebugModeUsesLights(RenderDebugMode mode) {
    return mode == RenderDebugMode::None || mode == RenderDebugMode::LightCount;
}
constexpr bool DebugModeUsesShadows(RenderDebugMode mode) {
    return mode == RenderDebugMode::None;
}

struct FrameUniforms {
    glm::mat4 viewProjection;
    glm::mat4 view;
    glm::vec4 cameraPosition;
    glm::vec4 frustum[6];
    glm::vec4 ambient;
    glm::vec4 viewport;
    glm::vec4 time;
    glm::mat4 inverseView;
    glm::vec4 projection; // tan(fov_x / 2), tan(fov_y / 2), near, far
    glm::uvec4 debug;     // RenderDebugMode, unused x3

    // `projection` must be a perspective projection (glm::perspective with depth 0..1).
    static FrameUniforms Make(const glm::mat4& view, const glm::mat4& projection, glm::vec2 viewportSize,
                              float seconds, float delta, float frameIndex,
                              glm::vec3 ambient = glm::vec3(0.03f),
                              RenderDebugMode debugMode = RenderDebugMode::None) {
        FrameUniforms f{};
        f.view = view;
        f.viewProjection = projection * view;
        f.cameraPosition = glm::vec4(glm::vec3(glm::inverse(view)[3]), 1.0f);
        const Frustum frustum = Frustum::FromViewProjection(f.viewProjection);
        for (int i = 0; i < 6; ++i) {
            f.frustum[i] = frustum.planes[static_cast<size_t>(i)];
        }
        f.ambient = glm::vec4(ambient, 0.0f);
        f.viewport = {viewportSize.x, viewportSize.y, 1.0f / viewportSize.x, 1.0f / viewportSize.y};
        f.time = {seconds, delta, frameIndex, 0.0f};
        f.inverseView = glm::inverse(view);
        // glm::perspectiveRH_ZO: m[0][0] = 1 / (aspect tan), m[1][1] = 1 / tan, m[2][2] = f / (n - f),
        // m[3][2] = -f n / (f - n).
        const float nearPlane = projection[3][2] / projection[2][2];
        const float farPlane = projection[3][2] / (projection[2][2] + 1.0f);
        f.projection = {1.0f / projection[0][0], 1.0f / projection[1][1], nearPlane, farPlane};
        f.debug = {static_cast<u32>(debugMode), 0u, 0u, 0u};
        return f;
    }
};
static_assert(sizeof(FrameUniforms) == 384);

} // namespace vt
