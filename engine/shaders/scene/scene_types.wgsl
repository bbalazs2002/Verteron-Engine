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

struct NodeRender {
    mesh : u32,        // NO_MESH: transform-only node
    material : u32,
    entity_index : u32,
    entity_generation : u32,
}
