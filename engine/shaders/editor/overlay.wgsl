// Editor viewport overlay, drawn over the tone-mapped scene: the ground grid (y = 0 plane, depth-tested
// against the scene depth) and the outline of the selected entities (edges in the entity-id buffer).
#include "scene/frame.wgsl"

const MAX_SELECTED : u32 = 32u;

struct Overlay {
    outline_color : vec4f, // linear, premultiplied by nothing (alpha blended)
    grid_color : vec4f,
    axis_x_color : vec4f,
    axis_z_color : vec4f,
    flags : vec4u,         // x: selected count, y: grid on
    selected : array<vec4u, 16>, // (index, generation) pairs, two per element
}

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<uniform> overlay : Overlay;
@group(0) @binding(2) var ids : texture_2d<u32>;

struct FullscreenOut {
    @builtin(position) position : vec4f,
    @location(0) ndc : vec2f,
}

@vertex
fn vs_fullscreen(@builtin(vertex_index) index : u32) -> FullscreenOut {
    let uv = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
    var out : FullscreenOut;
    out.ndc = uv * 2.0 - 1.0;
    out.position = vec4f(out.ndc, 0.0, 1.0);
    return out;
}

// ---- Grid ----

struct GridOut {
    @location(0) color : vec4f,
    @builtin(frag_depth) depth : f32,
}

// Antialiased line coverage of a grid with cells of `cell` units (derivatives passed in).
fn grid_coverage(coord : vec2f, derivative : vec2f, cell : f32) -> f32 {
    let c = coord / cell;
    let d = max(derivative / cell, vec2f(1e-4));
    let g = abs(fract(c - 0.5) - 0.5) / d;
    return 1.0 - min(min(g.x, g.y), 1.0);
}

@fragment
fn fs_grid(input : FullscreenOut) -> GridOut {
    // View ray through the pixel, intersected with the y = 0 plane.
    let dir_view = vec3f(input.ndc.x * frame.projection.x, input.ndc.y * frame.projection.y, -1.0);
    let dir = (frame.inverse_view * vec4f(dir_view, 0.0)).xyz;
    let origin = frame.camera_position.xyz;
    let safe_y = select(dir.y, -1e-6, abs(dir.y) < 1e-6);
    let t = -origin.y / safe_y;
    let hit = origin + dir * t;
    // Derivatives first (uniform control flow), then the discards.
    let derivative = fwidth(hit.xz);
    let minor = grid_coverage(hit.xz, derivative, 1.0);
    let major = grid_coverage(hit.xz, derivative, 10.0);
    let axis_x = 1.0 - min(abs(hit.z) / max(derivative.y, 1e-4), 1.0); // the x axis runs where z = 0
    let axis_z = 1.0 - min(abs(hit.x) / max(derivative.x, 1e-4), 1.0);
    if (overlay.flags.y == 0u || t <= 0.0) {
        discard;
    }
    let clip = frame.view_projection * vec4f(hit, 1.0);
    let depth = clip.z / clip.w;
    if (depth >= 1.0 || depth <= 0.0) {
        discard;
    }
    // Fade with distance and at grazing angles (where the lines would alias).
    let dist = length(hit - origin);
    let fade = (1.0 - smoothstep(25.0, 120.0, dist)) * smoothstep(0.02, 0.12, abs(dir.y) / length(dir));
    var color = overlay.grid_color.rgb;
    var alpha = max(minor * 0.45, major) * overlay.grid_color.a;
    if (axis_x > 0.0) {
        color = mix(color, overlay.axis_x_color.rgb, axis_x);
        alpha = max(alpha, axis_x * overlay.axis_x_color.a);
    }
    if (axis_z > 0.0) {
        color = mix(color, overlay.axis_z_color.rgb, axis_z);
        alpha = max(alpha, axis_z * overlay.axis_z_color.a);
    }
    alpha = alpha * fade;
    if (alpha < 0.004) {
        discard;
    }
    var out : GridOut;
    out.color = vec4f(color, alpha);
    out.depth = depth;
    return out;
}

// ---- Selection outline ----

fn is_selected(id : vec2u) -> bool {
    if (id.y == 0u) {
        return false;
    }
    let count = min(overlay.flags.x, MAX_SELECTED);
    for (var i = 0u; i < count; i = i + 1u) {
        let pair = overlay.selected[i / 2u];
        let entity = select(pair.xy, pair.zw, (i & 1u) == 1u);
        if (all(entity == id)) {
            return true;
        }
    }
    return false;
}

fn selected_at(p : vec2i, size : vec2i) -> bool {
    return is_selected(textureLoad(ids, clamp(p, vec2i(0), size - 1), 0).xy);
}

@fragment
fn fs_outline(input : FullscreenOut) -> @location(0) vec4f {
    if (overlay.flags.x == 0u) {
        discard;
    }
    let size = vec2i(textureDimensions(ids));
    let p = vec2i(input.position.xy);
    let center = selected_at(p, size);
    // 3x3 neighbourhood plus the four pixels at distance 2: a 2 px outline outside the silhouette.
    var edge = false;
    for (var dy = -1; dy <= 1; dy = dy + 1) {
        for (var dx = -1; dx <= 1; dx = dx + 1) {
            edge = edge || selected_at(p + vec2i(dx, dy), size) != center;
        }
    }
    edge = edge || selected_at(p + vec2i(2, 0), size) != center || selected_at(p - vec2i(2, 0), size) != center ||
           selected_at(p + vec2i(0, 2), size) != center || selected_at(p - vec2i(0, 2), size) != center;
    if (edge && !center) {
        return overlay.outline_color;
    }
    if (center) {
        return vec4f(overlay.outline_color.rgb, 0.07); // faint tint of the selected surface
    }
    discard;
    return vec4f(0.0);
}
