#include <gtest/gtest.h>

#include <map>
#include <string>

#include "asset/ObjImporter.h"

namespace vt {
namespace {

class MemoryFileReader final : public IFileReader {
public:
    std::map<std::string, std::string> files;
    std::optional<std::string> ReadText(std::string_view path) override {
        const auto it = files.find(std::string(path));
        return it != files.end() ? std::optional<std::string>(it->second) : std::nullopt;
    }
};

// A closed, consistently oriented unit cube with two materials and no normals.
constexpr const char* kCube = R"(
mtllib cube.mtl
o Cube
v 0 0 0
v 1 0 0
v 1 1 0
v 0 1 0
v 0 0 1
v 1 0 1
v 1 1 1
v 0 1 1
usemtl Red
f 1 4 3 2
f 5 6 7 8
f 1 2 6 5
usemtl Stone
f 2 3 7 6
f 3 4 8 7
f 4 1 5 8
)";

constexpr const char* kCubeMtl = R"(
newmtl Red
Ka 0.1 0.0 0.0
Kd 0.8 0.1 0.1
Ks 0.5 0.5 0.5
Ns 64
map_Kd red.png
newmtl Stone
Kd 0.5 0.5 0.5
norm stone_normal.png
disp -bm 0.08 -s 3 3 1 stone_height.png
d 0.75
)";

TEST(ObjImporter, ImportsClosedMeshWithMaterials) {
    MemoryFileReader files;
    files.files["models/cube.mtl"] = kCubeMtl;
    const ObjImportResult result = ObjImporter::Import(kCube, "models", &files);
    ASSERT_TRUE(result.success) << result.error;

    ASSERT_EQ(result.model.meshes.size(), 1u);
    const MeshData& mesh = result.model.meshes[0];
    EXPECT_EQ(mesh.name, "Cube");
    EXPECT_EQ(mesh.TriangleCount(), 12u);
    EXPECT_EQ(mesh.VertexCount(), 8u); // no normals/uvs in the source: positions are shared
    EXPECT_TRUE(mesh.closed);
    EXPECT_FALSE(mesh.hasSourceNormals);
    ASSERT_EQ(mesh.subMeshes.size(), 2u);
    EXPECT_EQ(mesh.subMeshes[0].indexCount + mesh.subMeshes[1].indexCount, 36u);

    // Generated normals point away from the cube center.
    for (usize v = 0; v < mesh.VertexCount(); ++v) {
        EXPECT_GT(glm::dot(mesh.normals[v], mesh.positions[v] - glm::vec3(0.5f)), 0.0f);
    }

    ASSERT_EQ(result.model.materials.size(), 2u);
    const MaterialDesc& red = result.model.materials[0];
    EXPECT_EQ(red.name, "Red");
    EXPECT_FLOAT_EQ(red.shininess, 64.0f);
    EXPECT_EQ(red.diffuseMap, "red.png");
    const MaterialDesc& stone = result.model.materials[1];
    EXPECT_EQ(stone.normalMap, "stone_normal.png");
    EXPECT_EQ(stone.heightMap, "stone_height.png");
    EXPECT_FLOAT_EQ(stone.reliefScale, 0.08f); // disp -bm
    EXPECT_FLOAT_EQ(stone.uvScale, 3.0f);      // disp -s
    EXPECT_EQ(stone.reliefMode, ReliefMode::ConeStep);
    EXPECT_FLOAT_EQ(stone.opacity, 0.75f);
}

TEST(ObjImporter, OpenMeshIsNotClosed) {
    const char* plane = "v 0 0 0\nv 1 0 0\nv 1 0 1\nv 0 0 1\nvn 0 1 0\nvt 0 0\nf 1/1/1 2/1/1 3/1/1 4/1/1\n";
    const ObjImportResult result = ObjImporter::Import(plane, "", nullptr);
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.model.meshes.size(), 1u);
    EXPECT_FALSE(result.model.meshes[0].closed);
    EXPECT_TRUE(result.model.meshes[0].hasSourceNormals);
    EXPECT_EQ(result.model.meshes[0].TriangleCount(), 2u);
}

TEST(ObjImporter, MissingMaterialLibraryIsAWarning) {
    const ObjImportResult result = ObjImporter::Import(kCube, "models", nullptr);
    ASSERT_TRUE(result.success);
    EXPECT_FALSE(result.model.warnings.empty());
    EXPECT_TRUE(result.model.materials.empty());
    EXPECT_EQ(result.model.meshes[0].subMeshes.size(), 1u); // all faces use the default material
}

} // namespace
} // namespace vt
