#include <gtest/gtest.h>

#include <random>

#include "geometry/MeshPacking.h"
#include "geometry/PrimitiveShapes.h"

namespace vt {
namespace {

// Every triangle faces away from the origin (counter-clockwise front faces, outward normals).
void ExpectOutwardWinding(const MeshData& mesh) {
    for (usize t = 0; t < mesh.indices.size(); t += 3) {
        const glm::vec3 a = mesh.positions[mesh.indices[t]];
        const glm::vec3 b = mesh.positions[mesh.indices[t + 1]];
        const glm::vec3 c = mesh.positions[mesh.indices[t + 2]];
        const glm::vec3 faceNormal = glm::cross(b - a, c - a);
        const glm::vec3 centroid = (a + b + c) / 3.0f;
        ASSERT_GT(glm::dot(faceNormal, centroid), 0.0f) << mesh.name << " triangle " << t / 3;
        ASSERT_GT(glm::dot(mesh.normals[mesh.indices[t]], centroid), 0.0f) << mesh.name << " normal " << t / 3;
    }
}

TEST(PrimitiveShapes, BoxAndSphereAreConsistent) {
    const MeshData box = CreateBox({2, 4, 6});
    EXPECT_EQ(box.VertexCount(), 24u);
    EXPECT_EQ(box.TriangleCount(), 12u);
    ExpectOutwardWinding(box);
    for (const glm::vec3& p : box.positions) {
        EXPECT_FLOAT_EQ(std::abs(p.x), 1.0f);
        EXPECT_FLOAT_EQ(std::abs(p.y), 2.0f);
        EXPECT_FLOAT_EQ(std::abs(p.z), 3.0f);
    }
    const MeshData sphere = CreateUvSphere(2.0f, 12, 6);
    EXPECT_EQ(sphere.TriangleCount(), 12u * 6u * 2u - 2u * 12u); // pole rows have one triangle per quad
    ExpectOutwardWinding(sphere);
    for (const glm::vec3& p : sphere.positions) {
        EXPECT_NEAR(glm::length(p), 2.0f, 1e-5f);
    }
}

TEST(MeshPacking, PacksVerticesAndPrimitives) {
    MeshData mesh = CreateBox();
    mesh.subMeshes = {{0, 18, 2}, {18, 18, -1}};
    PackedMesh packed;
    ASSERT_TRUE(PackMesh(mesh, packed));
    ASSERT_EQ(packed.vertices.size(), 24u);
    EXPECT_EQ(packed.vertices[5].normal[0], mesh.normals[5].x);
    EXPECT_EQ(packed.vertices[5].uv[1], mesh.uvs[5].y);
    ASSERT_EQ(packed.primitives.size(), 2u);
    EXPECT_EQ(packed.primitives[0].materialIndex, 2);
    EXPECT_EQ(packed.primitives[1].firstIndex, 18u);
    // Each submesh bound contains its own vertices.
    for (const PackedPrimitive& primitive : packed.primitives) {
        for (u32 i = 0; i < primitive.indexCount; ++i) {
            const glm::vec3 p = mesh.positions[mesh.indices[primitive.firstIndex + i]];
            EXPECT_LE(glm::length(p - primitive.bounds.center), primitive.bounds.radius);
        }
    }
}

TEST(MeshPacking, RejectsInconsistentMeshes) {
    std::string error;
    PackedMesh packed;
    MeshData mesh = CreateBox();
    mesh.indices.push_back(99);
    mesh.indices.push_back(0);
    mesh.indices.push_back(1);
    EXPECT_FALSE(PackMesh(mesh, packed, &error));
    EXPECT_NE(error.find("out of range"), std::string::npos);
    EXPECT_TRUE(packed.vertices.empty());
    mesh = CreateBox();
    mesh.uvs.pop_back();
    EXPECT_FALSE(PackMesh(mesh, packed, &error));
    mesh = CreateBox();
    mesh.subMeshes = {{30, 12, 0}};
    EXPECT_FALSE(PackMesh(mesh, packed, &error));
}

TEST(MeshPacking, BoundingSphereContainsRandomPointClouds) {
    std::mt19937 random(3);
    std::uniform_real_distribution<f32> coordinate(-10.0f, 10.0f);
    for (int round = 0; round < 50; ++round) {
        std::vector<glm::vec3> points(200);
        std::vector<u32> indices(points.size());
        for (u32 i = 0; i < points.size(); ++i) {
            points[i] = {coordinate(random), coordinate(random) * 0.2f, coordinate(random)};
            indices[i] = i;
        }
        const BoundingSphere sphere = ComputeBoundingSphere(points, indices, 0, static_cast<u32>(indices.size()));
        for (const glm::vec3& p : points) {
            ASSERT_LE(glm::length(p - sphere.center), sphere.radius);
        }
        EXPECT_LT(sphere.radius, 10.0f * 1.5f * 1.42f); // no wildly loose sphere
    }
}

} // namespace
} // namespace vt
