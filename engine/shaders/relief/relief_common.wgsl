#pragma once

// Upper bound of the per-pixel ray steps (the material's count is clamped to it; MaterialTable clamps too).
const RELIEF_MAX_STEPS : u32 = 256u;
// Relief mapping on ordinary meshes (Architecture 7.6), shared by cone_step.wgsl and linear_search.wgsl.
// Tangent space: the mesh surface is the top of the relief volume (z = 1) and the view ray marches down
// into it; heights are 0..1, horizontal distances in uv units. The tangent frame comes from screen-space
// derivatives, so meshes need no tangent attribute.
//
// The including shader declares `conemaps` (texture_2d_array<f32>, r = height, g = cone tangent) and
// `relief_sampler` (filtering, repeat) at module scope.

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

// Result of a relief ray march: where the ray met the height field, and how many steps that took.
struct ReliefHit {
    uv : vec2f,
    height : f32,
    steps : u32,
}

fn relief_height(uv : vec2f, layer : u32) -> f32 {
    return textureSampleLevel(conemaps, relief_sampler, uv, layer, 0.0).r;
}

// Tangent-space normal of the heightfield z = scale * h(u, v) from central differences.
fn relief_normal(uv : vec2f, layer : u32, scale : f32) -> vec3f {
    let texel = 1.0 / f32(textureDimensions(conemaps).x);
    let dx = relief_height(uv + vec2f(texel, 0.0), layer) - relief_height(uv - vec2f(texel, 0.0), layer);
    let dy = relief_height(uv + vec2f(0.0, texel), layer) - relief_height(uv - vec2f(0.0, texel), layer);
    return normalize(vec3f(-dx * scale / (2.0 * texel), -dy * scale / (2.0 * texel), 1.0));
}
