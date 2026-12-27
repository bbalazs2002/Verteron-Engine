// HDR -> display: exposure, filmic tone curve (ACES fit by Narkowicz 2015), sRGB encoding for the
// (non-sRGB) swap chain. One fullscreen triangle; the HDR target has the size of the output.
#include "common/color.wgsl"

struct ToneParams {
    exposure : f32,
    curve : u32, // 0 = ACES fit, 1 = clamp (debug: no tone curve)
}

@group(0) @binding(0) var<uniform> params : ToneParams;
@group(0) @binding(1) var hdr : texture_2d<f32>;

@vertex
fn vs_main(@builtin(vertex_index) index : u32) -> @builtin(position) vec4f {
    let uv = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
    return vec4f(uv * 2.0 - 1.0, 0.0, 1.0);
}

fn aces_fit(x : vec3f) -> vec3f {
    let a = 2.51;
    let b = 0.03;
    let c = 2.43;
    let d = 0.59;
    let e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), vec3f(0.0), vec3f(1.0));
}

@fragment
fn fs_main(@builtin(position) position : vec4f) -> @location(0) vec4f {
    let color = textureLoad(hdr, vec2i(position.xy), 0).rgb * params.exposure;
    var mapped = clamp(color, vec3f(0.0), vec3f(1.0));
    if (params.curve == 0u) {
        mapped = aces_fit(color);
    }
    return vec4f(linear_to_srgb(mapped), 1.0);
}
