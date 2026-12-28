// Editor entity-id pass: the camera's visible instances (early + late lists of the draw queue) write
// their entity (index, generation) into an rg32uint target. Used for click selection and the selection
// outline. Generation 0 (the clear value) means "no entity".
#include "scene/frame.wgsl"
#include "scene/scene_types.wgsl"

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(2) var<storage, read> renders : array<NodeRender>;
@group(0) @binding(3) var<storage, read> visible : array<u32>;
@group(3) @binding(0) var<uniform> batch : DrawBatch;

struct VertexOut {
    @builtin(position) clip_position : vec4f,
    @location(0) @interpolate(flat) id : vec2u,
}

@vertex
fn vs_main(@location(0) position : vec3f, @builtin(instance_index) instance : u32) -> VertexOut {
    let slot = visible[batch.instance_base + instance];
    var out : VertexOut;
    out.clip_position = frame.view_projection * world_matrices[slot] * vec4f(position, 1.0);
    out.id = vec2u(renders[slot].entity_index, renders[slot].entity_generation);
    return out;
}

@fragment
fn fs_main(input : VertexOut) -> @location(0) vec2u {
    return input.id;
}
