#include "scene/Particles.h"

#include <algorithm>
#include <cmath>

#include "scene/Hierarchy.h"

namespace vt {

ParticleEmitterDraw ParticleSync::Step(World& world, Entity e, f32 delta, bool consumeBursts) {
    ParticleEmitter& emitter = *world.Get<ParticleEmitter>(e);
    ParticleEmitterDraw draw;
    draw.key = (u64{e.generation} << 32) | e.index;
    draw.world = WorldMatrix(world, e);
    draw.capacity = std::clamp(emitter.maxParticles, 1u, kMaxParticlesPerEmitter);
    draw.delta = std::max(delta, 0.0f);
    draw.seed = static_cast<u32>(m_frame * 0x9E3779B9ull) ^ (e.index * 0x85EBCA6Bu);

    State& state = m_states[draw.key];
    if (state.capacity != draw.capacity) { // new emitter or new size: its slice starts empty
        state = State{};
        state.capacity = draw.capacity;
    }
    state.frame = m_frame;
    u32 spawn = 0;
    if (draw.delta > 0.0f) {
        if (emitter.emitting && emitter.rate > 0.0f) {
            state.carry += emitter.rate * draw.delta;
            const f32 whole = std::floor(state.carry);
            state.carry -= whole;
            spawn = static_cast<u32>(std::min(whole, static_cast<f32>(draw.capacity)));
        } else {
            state.carry = 0.0f;
        }
        if (consumeBursts && emitter.burst > 0) {
            spawn += emitter.burst;
            emitter.burst = 0;
        }
    }
    draw.spawnCount = std::min(spawn, draw.capacity);
    draw.spawnStart = state.cursor;
    state.cursor = (state.cursor + draw.spawnCount) % draw.capacity;

    // Sanitized copy for the GPU (the inspector and game code may write anything).
    draw.params = emitter;
    ParticleEmitter& p = draw.params;
    p.lifetimeMin = std::max(p.lifetimeMin, 0.01f);
    p.lifetimeMax = std::max(p.lifetimeMax, p.lifetimeMin);
    p.speedMin = std::max(p.speedMin, 0.0f);
    p.speedMax = std::max(p.speedMax, p.speedMin);
    p.spreadDegrees = std::clamp(p.spreadDegrees, 0.0f, 180.0f);
    p.shapeRadius = std::max(p.shapeRadius, 0.0f);
    p.drag = std::clamp(p.drag, 0.0f, 10.0f);
    p.blend = p.blend == static_cast<u32>(ParticleBlend::Alpha) ? p.blend : static_cast<u32>(ParticleBlend::Additive);
    return draw;
}

} // namespace vt
