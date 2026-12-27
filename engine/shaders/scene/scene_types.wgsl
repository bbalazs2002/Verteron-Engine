#pragma once
// GPU scene records. Layouts must match engine/scene/SceneSync.h.

const NO_SLOT : u32 = 0xFFFFFFFFu;
const NO_MESH : u32 = 0xFFFFFFFFu;

struct NodeTransform {
    position : vec3f,
    parent : u32,      // slot of the parent node or NO_SLOT
    rotation : vec4f,  // quaternion (x, y, z, w)
    scale : vec3f,
    depth : u32,
}

const RENDER_CASTS_SHADOWS : u32 = 1u;

struct NodeRender {
    mesh : u32,        // NO_MESH: transform-only node
    material : u32,
    entity_index : u32,
    entity_generation : u32,
    flags : u32,       // RENDER_* bits
}

// Mesh pool draw range and object-space bounding sphere (engine/gpu/GpuMeshPool.h).
struct Primitive {
    first_index : u32,
    index_count : u32,
    base_vertex : i32,
    alive : u32,
    bounds_center : vec3f,
    bounds_radius : f32,
}

// Per-draw constants of a (view, batch) pair (bind group 3, dynamic offset).
struct DrawBatch {
    instance_base : u32, // already includes the view's offset into the visible list
    view : u32,          // 0 = camera, 1.. = shadow view (index + 1)
}
