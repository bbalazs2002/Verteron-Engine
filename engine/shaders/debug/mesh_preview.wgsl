// Debug shading for mesh-pool draws: palette color by material index, Lambert lighting.
// Replaced by the Blinn-Phong shading model.
#include "scene/frame.wgsl"
#include "scene/scene_types.wgsl"

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(2) var<storage, read> renders : array<NodeRender>;
@group(0) @binding(3) var<storage, read> visible : array<u32>;
@group(3) @binding(0) var<uniform> batch : DrawBatch;

struct VertexIn {
    @location(0) position : vec3f,
    @location(1) normal : vec3f,
    @location(2) uv : vec2f,
}

struct VertexOut {
    @builtin(position) position : vec4f,
    @location(0) normal : vec3f,
    @location(1) @interpolate(flat) material : u32,
}

const PALETTE = array<vec3f, 6>(
    vec3f(0.961, 0.620, 0.043), vec3f(0.486, 0.424, 0.941), vec3f(0.220, 0.741, 0.973),
    vec3f(0.290, 0.871, 0.502), vec3f(0.957, 0.447, 0.714), vec3f(0.886, 0.910, 0.941));

@vertex
fn vs_main(input : VertexIn, @builtin(instance_index) instance : u32) -> VertexOut {
    let slot = visible[batch.instance_base + instance];
    let world = world_matrices[slot];
    var out : VertexOut;
    out.position = frame.view_projection * world * vec4f(input.position, 1.0);
    out.normal = (world * vec4f(input.normal, 0.0)).xyz;
    out.material = renders[slot].material;
    return out;
}

@fragment
fn fs_main(input : VertexOut) -> @location(0) vec4f {
    let base = PALETTE[input.material % 6u];
    let diffuse = max(dot(normalize(input.normal), frame.light_direction.xyz), 0.0);
    return vec4f(base * (0.18 + 0.82 * diffuse), 1.0);
}
