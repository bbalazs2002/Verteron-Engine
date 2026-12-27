#pragma once

// Procedural meshes (editor "Add primitive", demos, tests). Counter-clockwise front faces, outward normals.

#include "geometry/MeshData.h"

namespace vt {

// Axis-aligned box centred at the origin; 24 vertices (flat normals per face).
MeshData CreateBox(glm::vec3 size = glm::vec3(1.0f));

// UV sphere centred at the origin. `segments` around the equator (>= 3), `rings` from pole to pole (>= 2).
MeshData CreateUvSphere(f32 radius = 0.5f, u32 segments = 32, u32 rings = 16);

} // namespace vt
