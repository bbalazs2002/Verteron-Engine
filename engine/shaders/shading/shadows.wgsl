#pragma once
// Shadow views: one per shadow map tile in the atlas. The CPU writes the request part (tile, light,
// splits) when the plan changes; shadow_setup.wgsl writes the matrices every frame.
// Layout: engine/gpu/ShadowRenderer.h (GpuShadowView).

const SHADOW_SPOT : u32 = 0u;
const SHADOW_CASCADE : u32 = 1u;
const SHADOW_POINT : u32 = 2u; // one view per cube face: +X -X +Y -Y +Z -Z
const SHADOW_MAX_VIEWS : u32 = 6u; // per light: 6 cube faces, at most 4 cascades (ShadowPlanner)

// Cube face whose view covers `direction` (from the light): the major axis.
fn cube_face(direction : vec3f) -> u32 {
    let a = abs(direction);
    if (a.x >= a.y && a.x >= a.z) {
        return select(1u, 0u, direction.x >= 0.0);
    }
    if (a.y >= a.z) {
        return select(3u, 2u, direction.y >= 0.0);
    }
    return select(5u, 4u, direction.z >= 0.0);
}

// View direction of cube face `face`.
fn cube_face_axis(face : u32) -> vec3f {
    var axes = array<vec3f, 6>(vec3f(1.0, 0.0, 0.0), vec3f(-1.0, 0.0, 0.0), vec3f(0.0, 1.0, 0.0),
                               vec3f(0.0, -1.0, 0.0), vec3f(0.0, 0.0, 1.0), vec3f(0.0, 0.0, -1.0));
    return axes[min(face, 5u)];
}

struct ShadowView {
    view_projection : mat4x4f, // GPU
    frustum : array<vec4f, 6>, // GPU
    tile : vec4f,              // atlas uv offset (xy), uv scale (z), 1 / tile size in texels (w)
    light_slot : u32,          // scene node of the light
    kind : u32,                // SHADOW_SPOT or SHADOW_CASCADE
    split_near : f32,          // cascade: camera distance range
    split_far : f32,
    params : vec4f,            // spot/point: range, cos_outer; z: texel world size (GPU); w: cube face (point)
}

// Shadow factor (1 = lit) for a light with shadow views [first, first + count). 3x3 PCF with hardware
// comparison (each tap is itself a bilinear 2x2 comparison), clamped to the tile so that neighbouring
// tiles never bleed in. Normal offset plus slope-scaled bias against acne.
// The including shader declares `shadow_views` (array<ShadowView>), `shadow_atlas` (texture_depth_2d) and
// `shadow_compare` (sampler_comparison) at module scope (WGSL core has no storage pointer parameters).
#ifdef SHADOW_SAMPLING
fn shadow_factor(first : u32, view_count : u32, frame : Frame, position : vec3f, normal : vec3f, to_light : vec3f,
                 bias_texels : f32) -> f32 {
    let count = min(view_count, SHADOW_MAX_VIEWS); // a buffer value: bounded by a constant
    if (count == 0u) {
        return 1.0;
    }
    var index = first;
    let kind = shadow_views[first].kind;
    if (kind == SHADOW_POINT) {
        index = first + cube_face(-to_light);
    } else if (count > 1u) {
        // Cascades: pick by distance along the camera's view axis.
        let depth = dot(position - frame.camera_position.xyz, camera_forward(frame));
        var cascade = 0u;
        loop {
            if (cascade + 1u >= count || depth < shadow_views[first + cascade].split_far) {
                break;
            }
            cascade = cascade + 1u;
        }
        if (depth > shadow_views[first + count - 1u].split_far) {
            return 1.0; // beyond the shadow distance
        }
        index = first + cascade;
    }
    let view = shadow_views[index];
    var texel_world = view.params.z;
    if (view.kind != SHADOW_CASCADE) {
        // Perspective: the texel footprint grows with the distance to the light.
        let w = (view.view_projection * vec4f(position, 1.0)).w;
        texel_world = view.params.z * w;
    }
    let n_dot_l = clamp(dot(normal, to_light), 0.0, 1.0);
    let slope = sqrt(1.0 - n_dot_l * n_dot_l) / max(n_dot_l, 0.05);
    let offset_position = position + normal * texel_world * bias_texels * (1.0 + min(slope, 4.0));
    let clip = view.view_projection * vec4f(offset_position, 1.0);
    let ndc = clip.xyz / clip.w;
    if (ndc.z < 0.0 || ndc.z > 1.0) {
        return 1.0;
    }
    let local_uv = vec2f(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    let texel_uv = view.tile.z * view.tile.w; // one texel in atlas uv
    let low = view.tile.xy + vec2f(texel_uv * 1.5);
    let high = view.tile.xy + vec2f(view.tile.z) - vec2f(texel_uv * 1.5);
    let uv = view.tile.xy + local_uv * view.tile.z;
    var lit = 0.0;
    for (var y = -1; y <= 1; y = y + 1) {
        for (var x = -1; x <= 1; x = x + 1) {
            let tap = clamp(uv + vec2f(f32(x), f32(y)) * texel_uv, low, high);
            lit = lit + textureSampleCompareLevel(shadow_atlas, shadow_compare, tap, ndc.z);
        }
    }
    return lit / 9.0;
}
#endif
