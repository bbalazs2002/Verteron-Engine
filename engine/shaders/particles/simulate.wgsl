// Particle simulation (gpu/ParticleRenderer.h): one dispatch per emitter, one invocation per particle of its
// slice. The ring slots from `spawn start` (wrapping) up to the spawned count get new particles; in a fresh slice
// the others are cleared (dead), otherwise they integrate: velocity += acceleration * dt, then drag, then
// position += velocity * dt.

#include "particles/particle_types.wgsl"

@group(0) @binding(0) var<uniform> emitter : Emitter;
@group(0) @binding(1) var<storage, read_write> particles : array<Particle>;

const TAU : f32 = 6.28318530718;

// PCG hash (Jarzynski and Olano, "Hash Functions for GPU Rendering").
fn pcg(v : u32) -> u32 {
    let state = v * 747796405u + 2891336453u;
    let word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

// Uniform in [0, 1); advances the state.
fn random(state : ptr<function, u32>) -> f32 {
    *state = pcg(*state);
    return f32(*state >> 8u) * (1.0 / 16777216.0);
}

fn spawn(index : u32, dt : f32) -> Particle {
    var state = pcg(emitter.ids.x ^ pcg(index + 1u));
    // Position: uniform within a sphere of the shape radius, in the node's space.
    let z = random(&state) * 2.0 - 1.0;
    let phi = random(&state) * TAU;
    let ring = sqrt(max(1.0 - z * z, 0.0));
    let radius = emitter.sizes.z * pow(random(&state), 1.0 / 3.0);
    let offset = vec3f(ring * cos(phi), z, ring * sin(phi)) * radius;
    // Direction: uniform on the cap of the cone around +Y.
    let cos_theta = mix(1.0, emitter.sizes.w, random(&state));
    let sin_theta = sqrt(max(1.0 - cos_theta * cos_theta, 0.0));
    let around = random(&state) * TAU;
    let local_direction = vec3f(sin_theta * cos(around), cos_theta, sin_theta * sin(around));
    var direction = (emitter.world * vec4f(local_direction, 0.0)).xyz;
    let length_direction = length(direction);
    direction = select(vec3f(0.0, 1.0, 0.0), direction / length_direction, length_direction > 1e-6);
    let speed = mix(emitter.ranges.z, emitter.ranges.w, random(&state));
    let life = mix(emitter.ranges.x, emitter.ranges.y, random(&state));
    // Spread the frame's spawns over the frame: each starts a random part of `dt` old.
    let age = random(&state) * dt;
    let velocity = direction * speed;
    let position = (emitter.world * vec4f(offset, 1.0)).xyz + velocity * age;
    return Particle(vec4f(position, age), vec4f(velocity, life));
}

@compute @workgroup_size(64)
fn cs_simulate(@builtin(global_invocation_id) id : vec3u) {
    let capacity = emitter.slice.y;
    let index = id.x;
    if (index >= capacity) {
        return;
    }
    let slot = emitter.slice.x + index;
    let dt = emitter.acceleration.w;
    let ring = (index + capacity - emitter.slice.z) % capacity;
    if (ring < emitter.slice.w) {
        particles[slot] = spawn(index, dt);
        return;
    }
    if (emitter.ids.z != 0u) {
        // A fresh slice (a new emitter): the pool range may hold another emitter's old particles.
        particles[slot] = Particle(vec4f(0.0), vec4f(0.0));
        return;
    }
    var p = particles[slot];
    if (!particle_alive(p) || dt <= 0.0) {
        return;
    }
    var velocity = p.velocity_life.xyz + emitter.acceleration.xyz * dt;
    velocity = velocity * max(1.0 - emitter.motion.x * dt, 0.0);
    p.position_age = vec4f(p.position_age.xyz + velocity * dt, p.position_age.w + dt);
    p.velocity_life = vec4f(velocity, p.velocity_life.w);
    particles[slot] = p;
}
