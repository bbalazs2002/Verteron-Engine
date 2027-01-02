#pragma once
#include "relief/relief_common.wgsl"

// Linear search (Architecture 7.6 `linear_search`; the thesis' Frag_LinearSearch): fixed steps down the ray
// until it is below the surface, then a binary refinement between the last two points. Needs only the
// height channel, so it also works for maps without a (valid) cone channel; it can miss features thinner
// than a step.
fn linear_search_mapping(uv : vec2f, view_tangent : vec3f, layer : u32, scale : f32, steps : u32) -> ReliefHit {
    let v = vec3f(-view_tangent.xy / max(view_tangent.z, 0.05) * scale, -1.0);
    let count = clamp(steps, 1u, RELIEF_MAX_STEPS);
    let step = v / f32(count);
    var above = vec3f(uv, 1.0);
    var below = above;
    var hit = false;
    var taken = 0u;
    for (var i = 0u; i < count; i = i + 1u) {
        taken = taken + 1u;
        below = above + step;
        if (below.z <= relief_height(below.xy, layer)) {
            hit = true;
            break;
        }
        above = below;
    }
    if (!hit) {
        return ReliefHit(below.xy, below.z, taken);
    }
    for (var i = 0u; i < 6u; i = i + 1u) {
        let middle = 0.5 * (above + below);
        if (middle.z <= relief_height(middle.xy, layer)) {
            below = middle;
        } else {
            above = middle;
        }
    }
    return ReliefHit(below.xy, below.z, taken + 6u);
}
