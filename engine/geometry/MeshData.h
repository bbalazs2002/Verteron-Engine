#pragma once

// CPU-side triangle mesh produced by importers, before upload to the GPU mesh pool.

#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "core/Base.h"

namespace vt {

struct SubMesh {
    u32 firstIndex = 0;
    u32 indexCount = 0;
    i32 materialIndex = -1; // index into the imported material list, -1 = default material
};

struct MeshData {
    std::string name;
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals; // same length as positions
    std::vector<glm::vec2> uvs;     // same length as positions (zero if the source has none)
    std::vector<u32> indices;       // triangle list
    std::vector<SubMesh> subMeshes;
    bool hasSourceNormals = false;
    bool hasSourceUvs = false;
    // True if the surface is a closed 2-manifold (every edge shared by exactly two triangles with
    // opposite orientation). Only closed meshes can use the SolidMesh editing representation.
    bool closed = false;

    usize VertexCount() const { return positions.size(); }
    usize TriangleCount() const { return indices.size() / 3; }
};

} // namespace vt
