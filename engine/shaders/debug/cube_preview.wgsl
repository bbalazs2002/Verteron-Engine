// Debug preview: draws every renderable scene node as a unit cube (vertex pulling, no vertex buffers),
// colored by material index with simple Lambert lighting. Replaced by mesh-pool drawing and Blinn-Phong.
#include "scene/scene_types.wgsl"

struct Frame {
    view_projection : mat4x4f,
    light_direction : vec4f, // xyz: direction towards the light
}

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(2) var<storage, read> renders : array<NodeRender>;
@group(0) @binding(3) var<storage, read> renderable : array<u32>;

struct VertexOut {
    @builtin(position) position : vec4f,
    @location(0) normal : vec3f,
    @location(1) @interpolate(flat) material : u32,
}

// Verteron palette: beam, particle, sky, and friends.
const PALETTE = array<vec3f, 6>(
    vec3f(0.961, 0.620, 0.043), vec3f(0.486, 0.424, 0.941), vec3f(0.220, 0.741, 0.973),
    vec3f(0.290, 0.871, 0.502), vec3f(0.957, 0.447, 0.714), vec3f(0.886, 0.910, 0.941));

@vertex
fn vs_main(@builtin(vertex_index) vertex : u32, @builtin(instance_index) instance : u32) -> VertexOut {
    // 6 faces x 2 triangles; face f has normal axis f / 2 and sign from f % 2.
    let face = vertex / 6u;
    let corner = array<vec2f, 6>(vec2f(-1, -1), vec2f(1, -1), vec2f(1, 1), vec2f(-1, -1), vec2f(1, 1), vec2f(-1, 1))[vertex % 6u];
    let axis = face / 2u;
    let sign = select(-1.0, 1.0, face % 2u == 0u);
    var local : vec3f;
    var normal : vec3f;
    if (axis == 0u) {
        local = vec3f(sign, corner.y, corner.x * sign);
        normal = vec3f(sign, 0, 0);
    } else if (axis == 1u) {
        local = vec3f(corner.x * sign, sign, corner.y);
        normal = vec3f(0, sign, 0);
    } else {
        local = vec3f(corner.x, corner.y * sign, sign);
        normal = vec3f(0, 0, sign);
    }
    let slot = renderable[instance];
    let world = world_matrices[slot];
    var out : VertexOut;
    out.position = frame.view_projection * world * vec4f(local * 0.5, 1.0);
    out.normal = normalize((world * vec4f(normal, 0.0)).xyz);
    out.material = renders[slot].material;
    return out;
}

@fragment
fn fs_main(input : VertexOut) -> @location(0) vec4f {
    let base = PALETTE[input.material % 6u];
    let diffuse = max(dot(normalize(input.normal), frame.light_direction.xyz), 0.0);
    return vec4f(base * (0.18 + 0.82 * diffuse), 1.0);
}
