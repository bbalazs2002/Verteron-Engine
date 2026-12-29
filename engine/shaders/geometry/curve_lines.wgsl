// Curves as lines of constant pixel width (gpu/CurveLineRenderer.h): one instanced quad per segment between
// two samples, extended by the half width at both ends; the fragment keeps the pixels within the half width
// of the segment (a capsule), which also rounds the joins. Drawn into the HDR target after the forward pass,
// optionally tested against the scene depth (never written).

#include "scene/frame.wgsl"

struct LineDraw {
    world : mat4x4f,
    color : vec4f,  // linear, alpha
    params : vec4f, // x: width in pixels
}

@group(0) @binding(0) var<uniform> frame : Frame;
@group(1) @binding(0) var<uniform> draw : LineDraw;
@group(1) @binding(1) var<storage, read> curve_samples : array<vec4f>;

struct VertexOut {
    @builtin(position) position : vec4f,
    @location(0) @interpolate(linear) local : vec2f, // along the segment, across it (pixels)
    @location(1) @interpolate(flat) segment : vec2f, // segment length, half width (pixels)
}

// Moves `a` along a -> b onto the near plane (clip z = 0) when it is behind it.
fn clip_near(a : vec4f, b : vec4f) -> vec4f {
    if (a.z >= 0.0) {
        return a;
    }
    let t = a.z / (a.z - b.z);
    return mix(a, b, t);
}

@vertex
fn vs_main(@builtin(vertex_index) vertex : u32, @builtin(instance_index) segment : u32) -> VertexOut {
    var out : VertexOut;
    let p0 = frame.view_projection * (draw.world * vec4f(curve_samples[segment].xyz, 1.0));
    let p1 = frame.view_projection * (draw.world * vec4f(curve_samples[segment + 1u].xyz, 1.0));
    if (p0.z < 0.0 && p1.z < 0.0) {
        out.position = vec4f(2.0, 2.0, 2.0, 1.0); // behind the camera: outside the clip volume
        return out;
    }
    let a = clip_near(p0, p1);
    let b = clip_near(p1, p0);
    let half_viewport = 0.5 * frame.viewport.xy;
    let sa = a.xy / a.w * half_viewport;
    let sb = b.xy / b.w * half_viewport;
    let delta = sb - sa;
    let length_px = length(delta);
    var direction = vec2f(1.0, 0.0);
    if (length_px > 1e-4) {
        direction = delta / length_px;
    }
    let across_direction = vec2f(-direction.y, direction.x);
    let half_width = 0.5 * draw.params.x;
    let extent = half_width + 1.0; // one pixel for the anti-aliased edge
    // Corners: (end, side) for vertices 0..5 of two triangles.
    var ends = array<u32, 6>(0u, 1u, 0u, 0u, 1u, 1u);
    var sides = array<f32, 6>(-1.0, -1.0, 1.0, 1.0, -1.0, 1.0);
    let at_end = ends[vertex] == 1u;
    let side = sides[vertex];
    var base = a;
    var along = -extent;
    var offset = -direction * extent;
    if (at_end) {
        base = b;
        along = length_px + extent;
        offset = direction * extent;
    }
    offset = offset + across_direction * side * extent;
    out.position = vec4f(base.xy + offset / half_viewport * base.w, base.z, base.w);
    out.local = vec2f(along, side * extent);
    out.segment = vec2f(length_px, half_width);
    return out;
}

@fragment
fn fs_main(in : VertexOut) -> @location(0) vec4f {
    let nearest = clamp(in.local.x, 0.0, in.segment.x);
    let distance = length(vec2f(in.local.x - nearest, in.local.y));
    let coverage = clamp(in.segment.y + 0.5 - distance, 0.0, 1.0);
    if (coverage <= 0.0) {
        discard;
    }
    return vec4f(draw.color.rgb, draw.color.a * coverage);
}
