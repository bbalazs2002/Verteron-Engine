// GPU-driven culling: `reset` clears every batch's instance count, `cull` tests each renderable's world
// bounding sphere against the frustum and appends visible ones to its batch (atomic counter in the
// indirect draw arguments: indexCount, instanceCount, firstIndex, baseVertex, firstInstance).
#include "scene/frame.wgsl"
#include "scene/scene_types.wgsl"

struct CullParams {
    renderable_count : u32,
    batch_count : u32,
}

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<uniform> params : CullParams;
@group(0) @binding(2) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(3) var<storage, read> renders : array<NodeRender>;
@group(0) @binding(4) var<storage, read> renderable : array<u32>;
@group(0) @binding(5) var<storage, read> primitives : array<Primitive>;
@group(0) @binding(6) var<storage, read> primitive_draw : array<vec2u>; // (batch, instance base)
@group(0) @binding(7) var<storage, read_write> draw_args : array<atomic<u32>>;
@group(0) @binding(8) var<storage, read_write> visible : array<u32>;

@compute @workgroup_size(64)
fn reset(@builtin(global_invocation_id) id : vec3u) {
    if (id.x < params.batch_count) {
        atomicStore(&draw_args[id.x * 5u + 1u], 0u);
    }
}

@compute @workgroup_size(64)
fn cull(@builtin(global_invocation_id) id : vec3u) {
    if (id.x >= params.renderable_count) {
        return;
    }
    let slot = renderable[id.x];
    let primitive_id = renders[slot].mesh;
    if (primitive_id >= arrayLength(&primitives)) {
        return;
    }
    let primitive = primitives[primitive_id];
    if (primitive.alive == 0u) {
        return;
    }
    let world = world_matrices[slot];
    let center = (world * vec4f(primitive.bounds_center, 1.0)).xyz;
    let scale = max(length(world[0].xyz), max(length(world[1].xyz), length(world[2].xyz)));
    if (!sphere_in_frustum(frame, center, primitive.bounds_radius * scale)) {
        return;
    }
    let draw = primitive_draw[primitive_id];
    let index = atomicAdd(&draw_args[draw.x * 5u + 1u], 1u);
    visible[draw.y + index] = slot;
}
