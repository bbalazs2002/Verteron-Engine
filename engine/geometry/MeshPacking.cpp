#include "geometry/MeshPacking.h"

#include <cmath>
#include <string>

namespace vt {

BoundingSphere ComputeBoundingSphere(const std::vector<glm::vec3>& positions, const std::vector<u32>& indices,
                                     u32 firstIndex, u32 indexCount) {
    if (indexCount == 0) {
        return {};
    }
    auto at = [&](u32 i) { return positions[indices[firstIndex + i]]; };
    // Ritter: start from the point farthest from an arbitrary point, then the point farthest from that.
    const glm::vec3 start = at(0);
    glm::vec3 a = start;
    f32 best = -1.0f;
    for (u32 i = 0; i < indexCount; ++i) {
        const f32 d = glm::dot(at(i) - start, at(i) - start);
        if (d > best) {
            best = d;
            a = at(i);
        }
    }
    glm::vec3 b = a;
    best = -1.0f;
    for (u32 i = 0; i < indexCount; ++i) {
        const f32 d = glm::dot(at(i) - a, at(i) - a);
        if (d > best) {
            best = d;
            b = at(i);
        }
    }
    BoundingSphere sphere{(a + b) * 0.5f, glm::length(b - a) * 0.5f};
    // Grow the sphere to include every outlier.
    for (u32 i = 0; i < indexCount; ++i) {
        const glm::vec3 p = at(i);
        const f32 distance = glm::length(p - sphere.center);
        if (distance > sphere.radius) {
            const f32 radius = (sphere.radius + distance) * 0.5f;
            sphere.center += (p - sphere.center) * ((radius - sphere.radius) / distance);
            sphere.radius = radius;
        }
    }
    sphere.radius *= 1.0001f; // absorb rounding so every vertex tests inside
    return sphere;
}

bool PackMesh(const MeshData& mesh, PackedMesh& out, std::string* error) {
    out = {};
    auto fail = [&](std::string message) {
        if (error != nullptr) {
            *error = mesh.name + ": " + std::move(message);
        }
        out = {};
        return false;
    };
    const usize vertexCount = mesh.positions.size();
    if (mesh.normals.size() != vertexCount || mesh.uvs.size() != vertexCount) {
        return fail("positions, normals and uvs must have the same length");
    }
    if (mesh.indices.size() % 3 != 0) {
        return fail("index count is not a multiple of 3");
    }
    for (const u32 index : mesh.indices) {
        if (index >= vertexCount) {
            return fail("index " + std::to_string(index) + " out of range");
        }
    }

    out.vertices.resize(vertexCount);
    for (usize i = 0; i < vertexCount; ++i) {
        const glm::vec3& p = mesh.positions[i];
        const glm::vec3& n = mesh.normals[i];
        const glm::vec2& uv = mesh.uvs[i];
        out.vertices[i] = PackedVertex{{p.x, p.y, p.z}, {n.x, n.y, n.z}, {uv.x, uv.y}};
    }
    out.indices = mesh.indices;

    const auto addPrimitive = [&](u32 first, u32 count, i32 material) {
        out.primitives.push_back(
            PackedPrimitive{first, count, material, ComputeBoundingSphere(mesh.positions, mesh.indices, first, count)});
    };
    if (mesh.subMeshes.empty()) {
        addPrimitive(0, static_cast<u32>(mesh.indices.size()), -1);
    } else {
        for (const SubMesh& sub : mesh.subMeshes) {
            if (sub.firstIndex + sub.indexCount > mesh.indices.size() || sub.indexCount % 3 != 0) {
                return fail("submesh range is invalid");
            }
            addPrimitive(sub.firstIndex, sub.indexCount, sub.materialIndex);
        }
    }
    return true;
}

} // namespace vt
