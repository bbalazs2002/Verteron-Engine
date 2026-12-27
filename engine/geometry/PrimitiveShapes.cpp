#include "geometry/PrimitiveShapes.h"

#include <algorithm>
#include <cmath>

namespace vt {

MeshData CreateBox(glm::vec3 size) {
    MeshData mesh;
    mesh.name = "Box";
    const glm::vec3 h = size * 0.5f;
    // For each face: normal and two tangent axes (u, v) with u x v = normal.
    const glm::vec3 normals[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const glm::vec3 us[6] = {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}};
    for (u32 face = 0; face < 6; ++face) {
        const glm::vec3 n = normals[face];
        const glm::vec3 u = us[face];
        const glm::vec3 v = glm::cross(n, u);
        const u32 base = static_cast<u32>(mesh.positions.size());
        const glm::vec2 corners[4] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (const glm::vec2& c : corners) {
            mesh.positions.push_back((n + u * c.x + v * c.y) * h);
            mesh.normals.push_back(n);
            mesh.uvs.emplace_back((c.x + 1) * 0.5f, (1 - c.y) * 0.5f);
        }
        for (const u32 i : {0u, 1u, 2u, 0u, 2u, 3u}) {
            mesh.indices.push_back(base + i);
        }
    }
    mesh.hasSourceNormals = true;
    mesh.hasSourceUvs = true;
    mesh.closed = false; // faces do not share vertices; topologically closed only after welding
    return mesh;
}

MeshData CreateUvSphere(f32 radius, u32 segments, u32 rings) {
    segments = std::max(segments, 3u);
    rings = std::max(rings, 2u);
    MeshData mesh;
    mesh.name = "Sphere";
    constexpr f32 kPi = 3.14159265358979f;
    for (u32 ring = 0; ring <= rings; ++ring) {
        const f32 v = static_cast<f32>(ring) / static_cast<f32>(rings);
        const f32 theta = v * kPi;
        for (u32 segment = 0; segment <= segments; ++segment) {
            const f32 u = static_cast<f32>(segment) / static_cast<f32>(segments);
            const f32 phi = u * 2.0f * kPi;
            const glm::vec3 n(std::sin(theta) * std::cos(phi), std::cos(theta), -std::sin(theta) * std::sin(phi));
            mesh.positions.push_back(n * radius);
            mesh.normals.push_back(n);
            mesh.uvs.emplace_back(u, v);
        }
    }
    const u32 stride = segments + 1;
    for (u32 ring = 0; ring < rings; ++ring) {
        for (u32 segment = 0; segment < segments; ++segment) {
            const u32 a = ring * stride + segment;
            const u32 b = a + stride;
            if (ring != 0) {
                mesh.indices.insert(mesh.indices.end(), {a, b, a + 1});
            }
            if (ring != rings - 1) {
                mesh.indices.insert(mesh.indices.end(), {a + 1, b, b + 1});
            }
        }
    }
    mesh.hasSourceNormals = true;
    mesh.hasSourceUvs = true;
    return mesh;
}

} // namespace vt
