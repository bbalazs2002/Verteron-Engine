#pragma once

// Simple GPU particles (docs/Architecture.md 6.5). A ParticleEmitter on a node spawns billboards at its world
// position: `rate` per second while `emitting`, plus a one-off `burst`. Each particle starts at a random point
// within `shapeRadius`, moves along the node's +Y axis spread over a cone of `spreadDegrees` at a random speed,
// accelerates by `acceleration` (world space, e.g. gravity or wind), slows down by `drag`, and fades from the
// start to the end size and colour over its random lifetime. The simulation and the drawing run on the GPU
// (gpu/ParticleRenderer.h); the CPU only decides how many particles each emitter spawns in a frame
// (ParticleSync). Particles live in world space: moving the emitter leaves the old ones behind. At most
// `maxParticles` live at once per emitter; new ones replace the oldest.

#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "core/reflection/Reflection.h"
#include "ecs/World.h"
#include "scene/SceneComponents.h"

namespace vt {

enum class ParticleBlend : u32 { Additive = 0, Alpha = 1 };

struct ParticleEmitter {
    f32 rate = 30.0f;       // particles per second while emitting
    u32 burst = 0;          // spawned once at the next update, then reset to 0 (the engine consumes it)
    u32 maxParticles = 500; // live at once (1..65536)
    f32 lifetimeMin = 1.0f; // seconds
    f32 lifetimeMax = 2.0f;
    f32 speedMin = 1.0f;    // units per second
    f32 speedMax = 2.0f;
    f32 spreadDegrees = 25.0f; // half angle of the cone around the node's +Y axis (180: every direction)
    f32 shapeRadius = 0.0f;    // spawn within a sphere of this radius (0: at the node)
    glm::vec3 acceleration{0.0f, -1.0f, 0.0f}; // world space, units per second squared
    f32 drag = 0.0f;           // velocity lost per second (0..10)
    f32 startSize = 0.25f;     // billboard width in world units
    f32 endSize = 0.05f;
    glm::vec4 startColor{1.0f, 0.6f, 0.2f, 1.0f}; // linear, alpha (HDR: above 1 glows with additive blending)
    glm::vec4 endColor{1.0f, 0.15f, 0.02f, 0.0f};
    u32 blend = static_cast<u32>(ParticleBlend::Additive); // ParticleBlend
    bool emitting = true;
};
static_assert(sizeof(ParticleEmitter) == 100 && alignof(ParticleEmitter) == 4,
              "game code sees vt::ParticleEmitter with this layout (sdk.h)");

inline constexpr u32 kMaxParticlesPerEmitter = 65536;

// One emitter's work for the renderer this frame.
struct ParticleEmitterDraw {
    u64 key = 0;            // the entity (index and generation): keeps its slice of the particle buffer
    glm::mat4 world{1.0f};  // the node's world matrix (spawn position and the cone's axis)
    ParticleEmitter params;
    u32 capacity = 0;       // = params.maxParticles, clamped
    u32 spawnStart = 0;     // first ring slot written this frame
    u32 spawnCount = 0;     // particles spawned this frame (<= capacity)
    f32 delta = 0.0f;       // seconds simulated this frame (0: paused)
    u32 seed = 0;           // changes every frame (random numbers of the spawned particles)
};

// The CPU side of the particle system: per emitter the fractional spawn count carried to the next frame and the
// ring cursor. Update collects the emitters of the world with their world matrices (from the transform
// hierarchy) and decides the spawns; `simulate` (an entity filter) selects the emitters that advance this frame,
// the others are not drawn. Bursts are consumed (reset to 0 in the component) when `consumeBursts` is set.
class ParticleSync {
public:
    template <typename Filter>
    void Update(World& world, f32 delta, VisibilityView view, bool consumeBursts, Filter&& simulate,
                std::vector<ParticleEmitterDraw>& out) {
        out.clear();
        ++m_frame;
        std::vector<Entity> emitters;
        world.Select<const ParticleEmitter, const LocalTransform>().EachWithEntity(
            [&](Entity e, const ParticleEmitter&, const LocalTransform&) { emitters.push_back(e); });
        // After the iteration: the world matrix and the visibility read other components.
        for (const Entity e : emitters) {
            if (!IsHidden(world.GetConst<Visibility>(e), view) && simulate(e)) {
                out.push_back(Step(world, e, delta, consumeBursts));
            }
        }
        std::erase_if(m_states, [&](const auto& entry) { return entry.second.frame != m_frame; });
    }
    void Update(World& world, f32 delta, VisibilityView view, bool consumeBursts, std::vector<ParticleEmitterDraw>& out) {
        Update(world, delta, view, consumeBursts, [](Entity) { return true; }, out);
    }
    // Forgets every emitter's state (the renderer should drop its particles too).
    void Clear() { m_states.clear(); }

private:
    struct State {
        f32 carry = 0.0f; // fractional particles not spawned yet
        u32 cursor = 0;
        u32 capacity = 0;
        u64 frame = 0;
    };
    ParticleEmitterDraw Step(World& world, Entity e, f32 delta, bool consumeBursts);

    std::unordered_map<u64, State> m_states;
    u64 m_frame = 0;
};

} // namespace vt

VT_COMPONENT(vt::ParticleEmitter, 1, VT_FIELD(rate, vt::Range(0.0f, 10000.0f)), VT_FIELD(burst, vt::Range(0.0f, 65536.0f)),
             VT_FIELD(maxParticles, vt::Range(1.0f, 65536.0f)), VT_FIELD(lifetimeMin, vt::Range(0.01f, 60.0f)),
             VT_FIELD(lifetimeMax, vt::Range(0.01f, 60.0f)), VT_FIELD(speedMin, vt::Range(0.0f, 1000.0f)),
             VT_FIELD(speedMax, vt::Range(0.0f, 1000.0f)), VT_FIELD(spreadDegrees, vt::Range(0.0f, 180.0f)),
             VT_FIELD(shapeRadius, vt::Range(0.0f, 1000.0f)), VT_FIELD(acceleration),
             VT_FIELD(drag, vt::Range(0.0f, 10.0f)), VT_FIELD(startSize, vt::Range(0.0f, 100.0f)),
             VT_FIELD(endSize, vt::Range(0.0f, 100.0f)), VT_FIELD(startColor, vt::Color()),
             VT_FIELD(endColor, vt::Color()), VT_FIELD(blend, vt::EnumNames("Additive\0Alpha\0")),
             VT_FIELD(emitting));
