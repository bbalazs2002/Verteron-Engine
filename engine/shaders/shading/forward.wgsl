// Forward scene shading: vertices from the mesh pool, instance data from the GPU scene, lights from the
// light buffer, materials from the material table. The shading model is a permutation (IShadingModel).
#include "scene/frame.wgsl"
#include "scene/scene_types.wgsl"
#include "shading/lighting.wgsl"
#include "shading/clusters.wgsl"
#define SHADOW_SAMPLING
#include "shading/shadows.wgsl"
#include "relief/cone_step.wgsl"
#include "relief/linear_search.wgsl"

#define BLINN_PHONG 0
#pragma permutation SHADING_MODEL BLINN_PHONG
#if SHADING_MODEL == BLINN_PHONG
#include "shading/blinn_phong.wgsl"
#else
#error Unknown SHADING_MODEL
#endif

struct PassUniforms {
    light_count : u32,
}

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(2) var<storage, read> renders : array<NodeRender>;
@group(0) @binding(3) var<storage, read> visible : array<u32>;
@group(1) @binding(0) var<uniform> pass_uniforms : PassUniforms;
@group(1) @binding(1) var<storage, read> lights : array<Light>;
@group(1) @binding(2) var<storage, read> shadow_views : array<ShadowView>;
@group(1) @binding(3) var shadow_atlas : texture_depth_2d;
@group(1) @binding(4) var shadow_compare : sampler_comparison;
@group(1) @binding(5) var<storage, read> clusters : array<u32>;
@group(2) @binding(0) var<storage, read> materials : array<Material>;
@group(2) @binding(1) var conemaps : texture_2d_array<f32>;
@group(2) @binding(2) var relief_sampler : sampler;
@group(3) @binding(0) var<uniform> batch : DrawBatch;

struct VertexIn {
    @location(0) position : vec3f,
    @location(1) normal : vec3f,
    @location(2) uv : vec2f,
}

struct VertexOut {
    @builtin(position) clip_position : vec4f,
    @location(0) world_position : vec3f,
    @location(1) normal : vec3f,
    @location(2) uv : vec2f,
    @location(3) @interpolate(flat) material : u32,
}

// Normals transform with the inverse transpose; the adjugate is proportional to it and needs no division.
fn normal_matrix(world : mat4x4f) -> mat3x3f {
    let c0 = world[0].xyz;
    let c1 = world[1].xyz;
    let c2 = world[2].xyz;
    let adjugate = mat3x3f(cross(c1, c2), cross(c2, c0), cross(c0, c1));
    return adjugate * sign(dot(c0, cross(c1, c2)));
}

// Heat map: blue (0) -> cyan -> green -> yellow -> red (1).
fn heat(t : f32) -> vec3f {
    let x = clamp(t, 0.0, 1.0) * 4.0;
    return clamp(vec3f(x - 2.0, select(x, 4.0 - x, x > 2.0), 2.0 - x), vec3f(0.0), vec3f(1.0));
}

// Debug views (RenderDebugMode). Surfaces a view does not apply to are drawn in dim grey with a little
// shape shading, so the scene stays readable.
fn debug_view(surface : Surface, has_relief : bool, hit : ReliefHit, light_count : u32) -> vec3f {
    let shape = 0.04 + 0.06 * max(surface.normal.y, 0.0);
    let mode = frame.debug.x;
    if (mode == DEBUG_NORMALS) {
        // x -> red, y -> green, z -> blue; a surface facing +y is light green.
        return surface.normal * 0.5 + 0.5;
    }
    if (mode == DEBUG_UNLIT) {
        // Base colour under a soft sky/ground ambient (keeps the shapes readable without lights).
        let ambient = mix(vec3f(0.45, 0.43, 0.42), vec3f(0.95, 0.97, 1.0), surface.normal.y * 0.5 + 0.5);
        return surface.material.diffuse.rgb * ambient + surface.material.emission.rgb;
    }
    if (mode == DEBUG_LIGHT_COUNT) {
        // 0 lights: black; 8 or more: red.
        return select(heat(f32(light_count) / 8.0), vec3f(shape), light_count == 0u);
    }
    if (!has_relief) {
        return vec3f(shape);
    }
    if (mode == DEBUG_RELIEF_STEPS) {
        return heat(f32(hit.steps) / f32(max(surface.material.relief_steps, 1u)));
    }
    if (mode == DEBUG_RELIEF_HEIGHT) {
        return vec3f(clamp(hit.height, 0.0, 1.0));
    }
    // DEBUG_RELIEF_CONE: cone tangent 0..1 (1 = 45 degrees, open).
    return heat(1.0 - relief_cone(hit.uv, surface.material.relief_layer));
}

@vertex
fn vs_main(input : VertexIn, @builtin(instance_index) instance : u32) -> VertexOut {
    let slot = visible[batch.instance_base + instance];
    let world = world_matrices[slot];
    let world_position = world * vec4f(input.position, 1.0);
    var out : VertexOut;
    out.clip_position = frame.view_projection * world_position;
    out.world_position = world_position.xyz;
    out.normal = normal_matrix(world) * input.normal;
    out.uv = input.uv;
    out.material = renders[slot].material;
    return out;
}

@fragment
fn fs_main(input : VertexOut) -> @location(0) vec4f {
    let normal = normalize(input.normal);
    if (frame.debug.x == DEBUG_NO_MATERIALS) {
        // Geometry only, as cheap as possible: no material read, relief, lights or shadows. A sky/ground
        // term plus a view-facing term keep the shapes readable. (frame.debug is uniform, so this branch
        // does not break the uniformity the derivatives below need.)
        let to_camera = normalize(frame.camera_position.xyz - input.world_position);
        let sky = mix(0.35, 1.0, normal.y * 0.5 + 0.5);
        let facing = max(dot(normal, to_camera), 0.0);
        return vec4f(vec3f(0.62 * (0.55 * sky + 0.45 * facing)), 1.0);
    }
    var surface : Surface;
    surface.position = input.world_position;
    surface.normal = normal;
    surface.view = normalize(frame.camera_position.xyz - input.world_position);
    surface.material = materials[input.material];

    // Derivatives in uniform control flow (needed by the relief tangent frame).
    let uv = input.uv * surface.material.uv_scale;
    let dp_dx = dpdx(input.world_position);
    let dp_dy = dpdy(input.world_position);
    let duv_dx = dpdx(uv);
    let duv_dy = dpdy(uv);
    var relief_hit = ReliefHit(uv, 1.0, 0u);
    let has_relief = surface.material.relief_layer != NO_RELIEF && surface.material.relief_mode != RELIEF_NONE;
    if (has_relief) {
        let frame_tbn = cotangent_frame(surface.normal, dp_dx, dp_dy, duv_dx, duv_dy);
        let view_tangent = surface.view * frame_tbn; // = transpose(tbn) * view
        let layer = surface.material.relief_layer;
        if (surface.material.relief_mode == RELIEF_LINEAR_SEARCH) {
            relief_hit = linear_search_mapping(uv, view_tangent, layer, surface.material.relief_scale,
                                               surface.material.relief_steps);
        } else {
            relief_hit = cone_step_mapping(uv, view_tangent, layer, surface.material.relief_scale,
                                           surface.material.relief_steps);
        }
        let relief_uv = relief_hit.uv;
        surface.normal = normalize(frame_tbn * relief_normal(relief_uv, layer, surface.material.relief_scale));
    }

    var color = surface.material.emission.rgb + shade_ambient(surface, frame.ambient.rgb);
    // Only the lights of this fragment's cluster (forward+, shading/light_clusters.wgsl).
    let distance = dot(input.world_position - frame.camera_position.xyz, camera_forward(frame));
    let cluster = cluster_index(input.clip_position.xy, frame.viewport.xy, distance, frame.projection.z,
                                frame.projection.w) * CLUSTER_STRIDE;
    let cluster_count = min(clusters[cluster], CLUSTER_MAX_LIGHTS); // a buffer value: bounded by a constant
    if (frame.debug.x != DEBUG_NONE) {
        return vec4f(debug_view(surface, has_relief, relief_hit, cluster_count), 1.0);
    }
    for (var i = 0u; i < cluster_count; i = i + 1u) {
        let light = lights[clusters[cluster + 1u + i]];
        var sample = sample_light(light, world_matrices[light.slot], surface.position);
        if (light.shadow_count > 0u && any(sample.radiance > vec3f(0.0))) {
            sample.radiance = sample.radiance *
                shadow_factor(light.shadow_view, light.shadow_count, frame, surface.position, surface.normal,
                              sample.direction, light.shadow_bias);
        }
        color = color + shade_light(surface, sample);
    }
    // Linear HDR radiance; exposure, tone curve and output encoding happen in post/tonemap.wgsl.
    return vec4f(color, surface.material.diffuse.a);
}
