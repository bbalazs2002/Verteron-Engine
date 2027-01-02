#pragma once
// Cone step mapping (port of the thesis' RayMarch_common.glsl: getNextStep and
// findIntersection_coneStepMapping) in tangent space; see relief_common.wgsl for the conventions.
#include "relief/relief_common.wgsl"

// Minimum cone tangent of the 2x2 texels a bilinear fetch would blend: a safe bound (the thesis'
// INTERP_CONE). Coordinates wrap (repeat).
fn relief_cone(uv : vec2f, layer : u32) -> f32 {
    let size = vec2i(textureDimensions(conemaps));
    let position = fract(uv) * vec2f(size) - 0.5;
    let base = vec2i(floor(position));
    var cone = 1.0;
    for (var y = 0; y <= 1; y = y + 1) {
        for (var x = 0; x <= 1; x = x + 1) {
            let texel = (base + vec2i(x, y) + size) % size;
            cone = min(cone, textureLoad(conemaps, texel, layer, 0).g);
        }
    }
    return cone;
}

fn cone_step_mapping(uv : vec2f, view_tangent : vec3f, layer : u32, scale : f32, steps : u32) -> ReliefHit {
    // Ray from the top of the volume (z = 1) along -view, in (uv, height) units.
    let v = vec3f(-view_tangent.xy / max(view_tangent.z, 0.05) * scale, -1.0);
    let horizontal = length(v.xy);
    var point = vec3f(uv, 1.0);
    var taken = 0u;
    let count = min(steps, RELIEF_MAX_STEPS);
    for (var i = 0u; i < count; i = i + 1u) {
        let height = relief_height(point.xy, layer);
        if (point.z <= height) {
            break;
        }
        taken = taken + 1u;
        let tangent = max(relief_cone(point.xy, layer), 1e-4);
        // Advance to the boundary of the cone above the surface point (thesis getNextStep):
        // t = (z - h) tan / (horizontal - v.z tan).
        let t = (point.z - height) * tangent / (horizontal - v.z * tangent);
        point = point + v * max(t, 1e-4);
    }
    return ReliefHit(point.xy, point.z, taken);
}
