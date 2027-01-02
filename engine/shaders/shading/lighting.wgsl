#pragma once
// Shading-model independent lighting data: lights, materials and light sampling.
// Layouts: engine/scene/LightSync.h (Light), engine/render/MaterialTable.h (Material).

const MAX_LIGHTS : u32 = 256u; // LightSync's kMaxLights
const LIGHT_DIRECTIONAL : u32 = 0u;
const LIGHT_POINT : u32 = 1u;
const LIGHT_SPOT : u32 = 2u;

struct Light {
    color : vec3f,    // color * intensity, linear
    kind : u32,
    slot : u32,       // scene node whose world matrix places the light (-Z = direction)
    range : f32,
    cos_inner : f32,
    cos_outer : f32,
    casts_shadows : u32,
    shadow_view : u32,  // first shadow view, 0xFFFFFFFF: none
    shadow_count : u32,
    shadow_bias : f32,  // in shadow-map texels
}

const NO_RELIEF : u32 = 0xFFFFFFFFu;
const RELIEF_NONE : u32 = 0u;
const RELIEF_LINEAR_SEARCH : u32 = 1u;
const RELIEF_CONE_STEP : u32 = 2u;

struct Material {
    diffuse : vec4f,  // rgb, opacity
    specular : vec4f, // rgb, shininess
    ambient : vec4f,
    emission : vec4f,
    relief_layer : u32, // conemap layer or NO_RELIEF
    relief_scale : f32, // relief depth in uv units
    uv_scale : f32,
    relief_steps : u32,
    relief_mode : u32,  // RELIEF_*
    // Scalars, not a vec3u: a vec3u would align to 16 bytes and make the struct 112 bytes instead of the
    // 96 of GpuMaterial (engine/render/MaterialTable.h).
    reserved0 : u32,
    reserved1 : u32,
    reserved2 : u32,
}

struct Surface {
    position : vec3f,
    normal : vec3f,   // normalized, world space
    view : vec3f,     // normalized, towards the camera
    material : Material,
}

struct LightSample {
    direction : vec3f, // normalized, towards the light
    radiance : vec3f,
}

// Smooth window that reaches zero at `range` (no hard cut-off), times inverse-square falloff.
fn distance_attenuation(distance : f32, range : f32) -> f32 {
    let ratio = distance / range;
    let window = clamp(1.0 - ratio * ratio * ratio * ratio, 0.0, 1.0);
    return window * window / (distance * distance + 1.0);
}

fn sample_light(light : Light, world : mat4x4f, position : vec3f) -> LightSample {
    var result : LightSample;
    let backward = normalize(world[2].xyz); // the light shines along -Z
    if (light.kind == LIGHT_DIRECTIONAL) {
        result.direction = backward;
        result.radiance = light.color;
        return result;
    }
    let to_light = world[3].xyz - position;
    let distance = length(to_light);
    result.direction = to_light / max(distance, 1e-5);
    var radiance = light.color * distance_attenuation(distance, light.range);
    if (light.kind == LIGHT_SPOT) {
        let cos_angle = dot(result.direction, backward);
        radiance = radiance * smoothstep(light.cos_outer, light.cos_inner, cos_angle);
    }
    result.radiance = radiance;
    return result;
}
