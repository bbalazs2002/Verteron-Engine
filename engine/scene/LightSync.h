#pragma once

// Collects the scene's lights into GPU records each frame. Light positions and directions are not
// copied: the shader reads them from the light node's world matrix (computed on the GPU), so a moving
// light costs no upload. Lights are few, so the list is rebuilt per frame and uploaded only if changed.

#include <vector>

#include "core/Base.h"
#include "ecs/World.h"
#include "scene/SceneSync.h"

namespace vt {

constexpr u32 kMaxLights = 256;

// Matches `struct Light` in engine/shaders/shading/lighting.wgsl (32 bytes).
struct GpuLight {
    f32 color[3]; // color * intensity, linear
    u32 type;     // LightType
    u32 slot;     // scene node slot (world matrix)
    f32 range;
    f32 cosInner;
    f32 cosOuter;
};
static_assert(sizeof(GpuLight) == 32);

class LightSync {
public:
    explicit LightSync(World& world) : m_world(world) {}

    // Call after SceneSync::Sync(). Returns true if the light list changed.
    bool Sync(const SceneSync& scene);

    const std::vector<GpuLight>& Lights() const { return m_lights; }

private:
    World& m_world;
    std::vector<GpuLight> m_lights;
    std::vector<GpuLight> m_scratch;
    bool m_warnedOverflow = false;
};

} // namespace vt
