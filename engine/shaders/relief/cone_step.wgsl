#pragma once
// Cone step mapping on ordinary meshes (port of the thesis' RayMarch_common.glsl: getNextStep and
// findIntersection_coneStepMapping), in tangent space: the mesh surface is the top of the relief volume
// (z = 1) and the view ray marches down into it. The tangent frame comes from screen-space derivatives,
// so meshes need no tangent attribute.
//
// The including shader declares `conemaps` (texture_2d_array<f32>, r = height, g = cone tangent) and
// `relief_sampler` (filtering, repeat) at module scope.

struct ReliefResult {
    uv : vec2f,
    normal : vec3f, // world space
}

// Cotangent frame (Schüler, "Normal mapping without precomputed tangents"). The derivatives must be
// taken in uniform control flow, so the caller computes them up front.
fn cotangent_frame(normal : vec3f, dp_dx : vec3f, dp_dy : vec3f, duv_dx : vec2f, duv_dy : vec2f) -> mat3x3f {
    let dp2perp = cross(dp_dy, normal);
    let dp1perp = cross(normal, dp_dx);
    let t = dp2perp * duv_dx.x + dp1perp * duv_dy.x;
    let b = dp2perp * duv_dx.y + dp1perp * duv_dy.y;
    // The construction is scaled by det = dot(normal, cross(dp_dx, dp_dy)), whose sign depends on the
    // screen y convention (up in OpenGL, down in WebGPU); normalizing by the length alone would flip
    // T and B (and so invert the relief) under one of them. Keep the sign of det explicitly.
    let orientation = select(-1.0, 1.0, dot(normal, cross(dp_dx, dp_dy)) >= 0.0);
    let scale = orientation * inverseSqrt(max(max(dot(t, t), dot(b, b)), 1e-20));
    return mat3x3f(t * scale, b * scale, normal);
}

fn relief_height(uv : vec2f, layer : u32) -> f32 {
    return textureSampleLevel(conemaps, relief_sampler, uv, layer, 0.0).r;
}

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

fn cone_step_mapping(uv : vec2f, view_tangent : vec3f, layer : u32, scale : f32, steps : u32) -> vec2f {
    // Ray from the top of the volume (z = 1) along -view, in (uv, height) units.
    let v = vec3f(-view_tangent.xy / max(view_tangent.z, 0.05) * scale, -1.0);
    let horizontal = length(v.xy);
    var point = vec3f(uv, 1.0);
    for (var i = 0u; i < steps; i = i + 1u) {
        let height = relief_height(point.xy, layer);
        if (point.z <= height) {
            break;
        }
        let tangent = max(relief_cone(point.xy, layer), 1e-4);
        // Advance to the boundary of the cone above the surface point (thesis getNextStep):
        // t = (z - h) tan / (horizontal - v.z tan).
        let t = (point.z - height) * tangent / (horizontal - v.z * tangent);
        point = point + v * max(t, 1e-4);
    }
    return point.xy;
}

// Tangent-space normal of the heightfield z = scale * h(u, v) from central differences.
fn relief_normal(uv : vec2f, layer : u32, scale : f32) -> vec3f {
    let texel = 1.0 / f32(textureDimensions(conemaps).x);
    let dx = relief_height(uv + vec2f(texel, 0.0), layer) - relief_height(uv - vec2f(texel, 0.0), layer);
    let dy = relief_height(uv + vec2f(0.0, texel), layer) - relief_height(uv - vec2f(0.0, texel), layer);
    return normalize(vec3f(-dx * scale / (2.0 * texel), -dy * scale / (2.0 * texel), 1.0));
}
