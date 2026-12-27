// Computes world matrices one hierarchy level per dispatch: level L reads the matrices written by
// level L - 1 (WebGPU makes storage writes of one dispatch visible to the next).
#include "common/quaternion.wgsl"
#include "scene/scene_types.wgsl"

#ifndef WORKGROUP_SIZE
#define WORKGROUP_SIZE 64
#endif

struct LevelRange {
    offset : u32,
    count : u32,
}

@group(0) @binding(0) var<storage, read> nodes : array<NodeTransform>;
@group(0) @binding(1) var<storage, read> level_order : array<u32>;
@group(0) @binding(2) var<storage, read_write> world_matrices : array<mat4x4f>;
@group(1) @binding(0) var<uniform> level : LevelRange;

@compute @workgroup_size(WORKGROUP_SIZE)
fn main(@builtin(global_invocation_id) id : vec3u) {
    if (id.x >= level.count) {
        return;
    }
    let slot = level_order[level.offset + id.x];
    let node = nodes[slot];
    let local = compose_trs(node.position, node.rotation, node.scale);
    if (node.parent == NO_SLOT) {
        world_matrices[slot] = local;
    } else {
        world_matrices[slot] = world_matrices[node.parent] * local;
    }
}
