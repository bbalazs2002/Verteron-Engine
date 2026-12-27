#pragma once

// Converts importer output (MeshData) into the GPU mesh pool's formats: interleaved vertices and one
// primitive (draw range + bounding sphere) per submesh.

#include <vector>

#include <glm/glm.hpp>

#include "geometry/MeshData.h"

namespace vt {

// Matches the vertex layout of the mesh pool pipelines (32 bytes).
struct PackedVertex {
    f32 position[3];
    f32 normal[3];
    f32 uv[2];
};
static_assert(sizeof(PackedVertex) == 32);

struct BoundingSphere {
    glm::vec3 center{0.0f};
    f32 radius = 0.0f;
};

// Bounding sphere of the vertices referenced by indices[first, first + count) (Ritter's algorithm:
// within ~5-20% of the minimal sphere, linear time).
BoundingSphere ComputeBoundingSphere(const std::vector<glm::vec3>& positions, const std::vector<u32>& indices,
                                     u32 firstIndex, u32 indexCount);

struct PackedPrimitive {
    u32 firstIndex = 0; // relative to the mesh's own index range
    u32 indexCount = 0;
    i32 materialIndex = -1;
    BoundingSphere bounds;
};

struct PackedMesh {
    std::vector<PackedVertex> vertices;
    std::vector<u32> indices;
    std::vector<PackedPrimitive> primitives; // one per submesh (one for the whole mesh if it has none)
};

// Returns false (and leaves `out` empty) if the mesh is inconsistent: attribute arrays of different
// lengths, an index out of range, or an index count that is not a multiple of 3.
bool PackMesh(const MeshData& mesh, PackedMesh& out, std::string* error = nullptr);

} // namespace vt
