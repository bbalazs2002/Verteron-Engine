// Particle drawing (gpu/ParticleRenderer.h): one instanced draw per emitter, a camera-facing quad per particle
// of its slice (dead ones collapse outside the clip volume). Size and colour go from the start to the end values
// over the particle's life; the fragment is a soft disc, written premultiplied (the pipeline adds it, or blends
// it over). Unlit, into the HDR target after the forward pass, tested against the scene depth (never written).
// Overdraw limits (a burst right in front of the camera must not cover the screen hundreds of times):
//   - a quad is at most PARTICLE_MAX_SCREEN of the viewport height across (it shrinks in world size instead);
//   - a particle closer to the camera than PARTICLE_FADE_FAR times its half size fades out, and at
//     PARTICLE_FADE_NEAR times it is gone (no fragments at all).

const PARTICLE_MAX_SCREEN : f32 = 0.35;
const PARTICLE_FADE_NEAR : f32 = 1.0;
const PARTICLE_FADE_FAR : f32 = 4.0;

#include "scene/frame.wgsl"
#include "particles/particle_types.wgsl"

@group(0) @binding(0) var<uniform> frame : Frame;
@group(1) @binding(0) var<uniform> emitter : Emitter;
@group(1) @binding(1) var<storage, read> particles : array<Particle>;

struct VertexOut {
    @builtin(position) position : vec4f,
    @location(0) corner : vec2f,
    @location(1) color : vec4f,
}

@vertex
fn vs_main(@builtin(vertex_index) vertex : u32, @builtin(instance_index) instance : u32) -> VertexOut {
    var out : VertexOut;
    let p = particles[emitter.slice.x + instance];
    if (!particle_alive(p)) {
        out.position = vec4f(2.0, 2.0, 2.0, 1.0); // outside the clip volume
        return out;
    }
    let t = clamp(p.position_age.w / p.velocity_life.w, 0.0, 1.0);
    var half_size = 0.5 * max(mix(emitter.sizes.x, emitter.sizes.y, t), 0.0);
    // Distance along the view axis (the clip w of a perspective projection).
    let depth = dot(p.position_age.xyz - frame.camera_position.xyz, camera_forward(frame));
    let fade = smoothstep(PARTICLE_FADE_NEAR * half_size, PARTICLE_FADE_FAR * half_size, depth);
    if (!(fade > 0.004)) { // also NaN
        out.position = vec4f(2.0, 2.0, 2.0, 1.0); // too close (or behind the camera): nothing to draw
        return out;
    }
    // At this depth the viewport is 2 * depth * tan(fov_y / 2) high: cap the quad at a share of that.
    half_size = min(half_size, PARTICLE_MAX_SCREEN * depth * frame.projection.y);
    var corners = array<vec2f, 6>(vec2f(-1.0, -1.0), vec2f(1.0, -1.0), vec2f(-1.0, 1.0), vec2f(-1.0, 1.0),
                                  vec2f(1.0, -1.0), vec2f(1.0, 1.0));
    let corner = corners[vertex];
    let right = frame.inverse_view[0].xyz;
    let up = frame.inverse_view[1].xyz;
    let world = p.position_age.xyz + (right * corner.x + up * corner.y) * half_size;
    out.position = frame.view_projection * vec4f(world, 1.0);
    out.corner = corner;
    out.color = mix(emitter.start_color, emitter.end_color, t);
    out.color.a = out.color.a * fade;
    return out;
}

@fragment
fn fs_main(in : VertexOut) -> @location(0) vec4f {
    let d = length(in.corner);
    if (d >= 1.0) {
        discard;
    }
    let alpha = clamp(in.color.a, 0.0, 1.0) * (1.0 - smoothstep(0.0, 1.0, d));
    return vec4f(max(in.color.rgb, vec3f(0.0)) * alpha, alpha);
}
