#pragma once

// Collects the scene's lights into GPU records each frame. Light positions and directions are not
// copied: the shader reads them from the light node's world matrix (computed on the GPU), so a moving
// light costs no upload. Lights are few, so the list is rebuilt per frame and uploaded only if changed.

#include <vector>

#include <glm/vec3.hpp>

#include "core/Base.h"
#include "ecs/World.h"
#include "scene/SceneSync.h"

namespace vt {

constexpr u32 kMaxLights = 256;
constexpr u32 kNoShadow = 0xFFFFFFFFu;

// Matches `struct Light` in engine/shaders/shading/lighting.wgsl (48 bytes).
struct GpuLight {
    f32 color[3]; // color * intensity, linear
    u32 type;     // LightType
    u32 slot;     // scene node slot (world matrix)
    f32 range;
    f32 cosInner;
    f32 cosOuter;
    u32 castsShadows;  // from the component; the shadow planner fills the two fields below
    u32 shadowView;    // first shadow view (kNoShadow: unshadowed)
    u32 shadowCount;   // number of views (cascades)
    f32 shadowBias;    // depth bias in shadow-map texels
};
static_assert(sizeof(GpuLight) == 48);

// The scene's ambient light: the sum of its Ambient lights (color * intensity), or a faint default when it has
// none, so that unlit sides are not pitch black.
inline constexpr f32 kDefaultAmbient = 0.02f;
glm::vec3 SceneAmbient(const World& world);

class LightSync {
public:
    explicit LightSync(World& world) : m_world(world) {}

    // Call after SceneSync::Sync(). Returns true if the light list changed.
    bool Sync(const SceneSync& scene);

    // Diagnostics (the editor's ?gpu= URL options): only directional lights, or no shadows at all.
    void SetDirectionalOnly(bool on) { m_directionalOnly = on; }
    void SetShadowsEnabled(bool on) { m_shadows = on; }

    const std::vector<GpuLight>& Lights() const { return m_lights; }
    // For the shadow planner, which fills shadowView/shadowCount after a change.
    std::vector<GpuLight>& MutableLights() { return m_lights; }

private:
    World& m_world;
    std::vector<GpuLight> m_lights;
    std::vector<GpuLight> m_scratch;
    bool m_warnedOverflow = false;
    bool m_directionalOnly = false;
    bool m_shadows = true;
};

} // namespace vt
