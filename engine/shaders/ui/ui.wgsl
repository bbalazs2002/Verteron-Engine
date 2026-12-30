// Game UI (docs/Architecture.md 10): screen-space quads, instanced six vertices each.
//   occluder: opaque UI rectangles written into the scene depth at the near plane before the 3D passes, so the
//             depth test and the Hi-Z occlusion culling skip the scene behind them (depth only, no colour);
//   quads:    rounded rectangles and SDF glyphs drawn over the tone-mapped image (display-encoded target).
#include "common/color.wgsl"

struct UiScreen {
    size : vec2f, // render-target pixels
    pad : vec2f,
}

struct UiQuad {
    min : vec2f,
    max : vec2f,
    uv_min : vec2f,
    uv_max : vec2f,
    color : vec4f, // linear RGBA
    radius : f32,
    kind : u32,    // 0 rounded rectangle, 1 glyph
    pad : vec2f,
}

@group(0) @binding(0) var<uniform> screen : UiScreen;
@group(0) @binding(1) var<storage, read> quads : array<UiQuad>;
@group(0) @binding(2) var<storage, read> occluders : array<vec4f>;
@group(0) @binding(3) var atlas : texture_2d<f32>;
@group(0) @binding(4) var atlas_sampler : sampler;

// Corner `index` (0..5, two triangles) of the rectangle lo..hi.
fn corner(index : u32, lo : vec2f, hi : vec2f) -> vec2f {
    var c = array<vec2f, 6>(vec2f(0.0, 0.0), vec2f(1.0, 0.0), vec2f(0.0, 1.0), vec2f(0.0, 1.0), vec2f(1.0, 0.0),
                            vec2f(1.0, 1.0)); // var: indexed dynamically
    return mix(lo, hi, c[index]);
}

fn to_clip(pixel : vec2f) -> vec2f {
    return vec2f(pixel.x / screen.size.x * 2.0 - 1.0, 1.0 - pixel.y / screen.size.y * 2.0);
}

@vertex
fn vs_occluder(@builtin(vertex_index) vertex : u32, @builtin(instance_index) instance : u32) -> @builtin(position) vec4f {
    let r = occluders[instance];
    return vec4f(to_clip(corner(vertex, r.xy, r.zw)), 0.0, 1.0); // depth 0: in front of everything
}

struct VsOut {
    @builtin(position) position : vec4f,
    @location(0) local : vec2f, // pixels from the quad centre
    @location(1) uv : vec2f,
    @location(2) @interpolate(flat) quad : u32,
}

@vertex
fn vs_main(@builtin(vertex_index) vertex : u32, @builtin(instance_index) instance : u32) -> VsOut {
    let q = quads[instance];
    let pixel = corner(vertex, q.min, q.max);
    var out : VsOut;
    out.position = vec4f(to_clip(pixel), 0.0, 1.0);
    out.local = pixel - 0.5 * (q.min + q.max);
    out.uv = corner(vertex, q.uv_min, q.uv_max);
    out.quad = instance;
    return out;
}

@fragment
fn fs_main(in : VsOut) -> @location(0) vec4f {
    let q = quads[in.quad];
    // Signed distance glyph: 0.5 is the edge; the screen-space derivative gives a one-pixel soft edge. Sampled
    // for every quad: textureSample and fwidth need uniform control flow.
    let d = textureSample(atlas, atlas_sampler, in.uv).r;
    let w = max(fwidth(d) * 0.75, 1e-4);
    var coverage = smoothstep(0.5 - w, 0.5 + w, d);
    if (q.kind != 1u) {
        // Rounded rectangle: signed distance to the box with corner radius r, antialiased over one pixel.
        let half_size = 0.5 * (q.max - q.min);
        let r = min(q.radius, min(half_size.x, half_size.y));
        let p = abs(in.local) - (half_size - vec2f(r));
        let dist = length(max(p, vec2f(0.0))) + min(max(p.x, p.y), 0.0) - r;
        coverage = clamp(0.5 - dist, 0.0, 1.0);
    }
    let alpha = q.color.a * coverage;
    return vec4f(linear_to_srgb(clamp(q.color.rgb, vec3f(0.0), vec3f(1.0))) * alpha, alpha); // premultiplied
}
