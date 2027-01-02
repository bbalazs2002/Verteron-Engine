#pragma once
// Shared by the particle simulation and drawing (gpu/ParticleRenderer.h). Layout of `Emitter`: EmitterGpu in
// engine/gpu/ParticleRenderer.cpp (one 256-byte slot per emitter, bound with a dynamic offset). Particles live in
// one pool; `slice.x` is the emitter's first particle in it.

struct Emitter {
    world : mat4x4f,       // the emitter node's world matrix
    start_color : vec4f,   // linear, alpha
    end_color : vec4f,
    acceleration : vec4f,  // xyz: world acceleration; w: seconds simulated this frame
    sizes : vec4f,         // start size, end size, shape radius, cos(spread)
    ranges : vec4f,        // lifetime min, max; speed min, max
    motion : vec4f,        // x: drag
    slice : vec4u,         // first particle, capacity, first spawned ring slot, spawned count
    ids : vec4u,           // x: random seed of this frame; y: blend (0 additive, 1 alpha); z: fresh slice (clear it)
}

// A particle is dead when its lifetime is 0 (never spawned) or its age passed the lifetime.
struct Particle {
    position_age : vec4f, // world position, age in seconds
    velocity_life : vec4f, // world velocity, lifetime in seconds
}

fn particle_alive(p : Particle) -> bool {
    return p.velocity_life.w > 0.0 && p.position_age.w < p.velocity_life.w;
}
