// Particle drawing (gpu/ParticleRenderer.h): one instanced draw per emitter, a camera-facing quad per particle
// of its slice (dead ones collapse outside the clip volume). Size and colour go from the start to the end values
// over the particle's life; the fragment is a soft disc, written premultiplied (the pipeline adds it, or blends
// it over). Unlit, into the HDR target after the forward pass, tested against the scene depth (never written).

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
    let size = mix(emitter.sizes.x, emitter.sizes.y, t);
    var corners = array<vec2f, 6>(vec2f(-1.0, -1.0), vec2f(1.0, -1.0), vec2f(-1.0, 1.0), vec2f(-1.0, 1.0),
                                  vec2f(1.0, -1.0), vec2f(1.0, 1.0));
    let corner = corners[vertex];
    let right = frame.inverse_view[0].xyz;
    let up = frame.inverse_view[1].xyz;
    let world = p.position_age.xyz + (right * corner.x + up * corner.y) * (0.5 * size);
    out.position = frame.view_projection * vec4f(world, 1.0);
    out.corner = corner;
    out.color = mix(emitter.start_color, emitter.end_color, t);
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
