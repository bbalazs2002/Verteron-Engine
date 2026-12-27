// Depth-only rendering of shadow casters into an atlas tile (the viewport selects the tile).
#include "scene/frame.wgsl"
#include "scene/scene_types.wgsl"
#include "shading/shadows.wgsl"

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(2) var<storage, read> renders : array<NodeRender>;
@group(0) @binding(3) var<storage, read> visible : array<u32>;
@group(1) @binding(0) var<storage, read> shadow_views : array<ShadowView>;
@group(3) @binding(0) var<uniform> batch : DrawBatch;

@vertex
fn vs_main(@location(0) position : vec3f, @builtin(instance_index) instance : u32) -> @builtin(position) vec4f {
    let slot = visible[batch.instance_base + instance];
    return shadow_views[batch.view - 1u].view_projection * world_matrices[slot] * vec4f(position, 1.0);
}
