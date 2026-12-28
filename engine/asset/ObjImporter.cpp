#include "asset/ObjImporter.h"

#include <map>
#include <sstream>
#include <unordered_map>

#define TINYOBJLOADER_IMPLEMENTATION
#include <tiny_obj_loader.h>

#include "core/Format.h"
#include "geometry/MeshTopology.h"

namespace vt {

namespace {

// Resolves "mtllib" statements through an IFileReader.
class MtlReader final : public tinyobj::MaterialReader {
public:
    MtlReader(std::string_view baseDirectory, IFileReader* files) : m_baseDirectory(baseDirectory), m_files(files) {}

    bool operator()(const std::string& name, std::vector<tinyobj::material_t>* materials,
                    std::map<std::string, int>* materialMap, std::string* warning, std::string* error) override {
        if (m_files == nullptr) {
            *warning += Format("Material library '{}' skipped: no file reader.\n", name);
            return false;
        }
        std::string path = m_baseDirectory;
        if (!path.empty() && path.back() != '/') {
            path += '/';
        }
        path += name;
        const std::optional<std::string> text = m_files->ReadText(path);
        if (!text) {
            *warning += Format("Material library '{}' not found.\n", path);
            return false;
        }
        std::istringstream stream(*text);
        tinyobj::LoadMtl(materialMap, materials, &stream, warning, error);
        return true;
    }

private:
    std::string m_baseDirectory;
    IFileReader* m_files;
};

glm::vec3 ToVec3(const tinyobj::real_t (&v)[3]) {
    return {static_cast<f32>(v[0]), static_cast<f32>(v[1]), static_cast<f32>(v[2])};
}

MaterialDesc ConvertMaterial(const tinyobj::material_t& m) {
    MaterialDesc desc;
    desc.name = m.name;
    desc.ambient = ToVec3(m.ambient);
    desc.diffuse = ToVec3(m.diffuse);
    desc.specular = ToVec3(m.specular);
    desc.emission = ToVec3(m.emission);
    desc.shininess = static_cast<f32>(m.shininess);
    desc.opacity = static_cast<f32>(m.dissolve);
    desc.diffuseMap = m.diffuse_texname;
    desc.specularMap = m.specular_texname;
    desc.shininessMap = m.specular_highlight_texname;
    desc.normalMap = !m.normal_texname.empty() ? m.normal_texname : m.bump_texname;
    desc.heightMap = m.displacement_texname;
    desc.emissionMap = m.emissive_texname;
    // Relief options on the height map: `disp -bm <depth> -s <u> <v> <w> map.png`. -bm is the relief depth
    // in uv units (MTL calls it the bump multiplier), -s the uv tiling (u component; relief needs uniform
    // tiling). -s always takes three numbers: with fewer the parser takes the file name as the next one.
    if (!desc.heightMap.empty()) {
        if (m.displacement_texopt.bump_multiplier != static_cast<tinyobj::real_t>(1.0)) {
            desc.reliefScale = static_cast<f32>(m.displacement_texopt.bump_multiplier);
        }
        desc.uvScale = static_cast<f32>(m.displacement_texopt.scale[0]);
    }
    return desc;
}

struct VertexKey {
    int position;
    int normal;
    int uv;
    bool operator==(const VertexKey&) const = default;
};

struct VertexKeyHash {
    usize operator()(const VertexKey& k) const noexcept {
        u64 h = static_cast<u32>(k.position);
        h = h * 0x9E3779B97F4A7C15ull ^ static_cast<u32>(k.normal);
        h = h * 0x9E3779B97F4A7C15ull ^ static_cast<u32>(k.uv);
        return static_cast<usize>(h ^ (h >> 29));
    }
};

MeshData BuildMesh(const tinyobj::attrib_t& attrib, const tinyobj::shape_t& shape, usize materialCount) {
    MeshData mesh;
    mesh.name = shape.name;
    const auto& indices = shape.mesh.indices;
    const usize faceCount = shape.mesh.num_face_vertices.size();

    // Group faces by material so that each material becomes one contiguous sub-mesh.
    std::map<i32, std::vector<usize>> facesByMaterial;
    for (usize face = 0; face < faceCount; ++face) {
        i32 material = face < shape.mesh.material_ids.size() ? shape.mesh.material_ids[face] : -1;
        if (material < -1 || material >= static_cast<i32>(materialCount)) {
            material = -1;
        }
        facesByMaterial[material].push_back(face);
    }

    std::unordered_map<VertexKey, u32, VertexKeyHash> vertexOf;
    std::vector<u32> sourcePosition; // per output vertex: OBJ position index (for topology and normals)
    std::vector<u32> positionTriangles;
    bool anyNormal = false;
    bool anyUv = false;

    for (const auto& [material, faces] : facesByMaterial) {
        SubMesh sub;
        sub.firstIndex = static_cast<u32>(mesh.indices.size());
        sub.materialIndex = material;
        for (usize face : faces) {
            for (usize corner = 0; corner < 3; ++corner) {
                const tinyobj::index_t& idx = indices[face * 3 + corner];
                const VertexKey key{idx.vertex_index, idx.normal_index, idx.texcoord_index};
                auto [it, inserted] = vertexOf.try_emplace(key, static_cast<u32>(mesh.positions.size()));
                if (inserted) {
                    const usize p = static_cast<usize>(idx.vertex_index) * 3;
                    mesh.positions.emplace_back(attrib.vertices[p], attrib.vertices[p + 1], attrib.vertices[p + 2]);
                    if (idx.normal_index >= 0) {
                        const usize n = static_cast<usize>(idx.normal_index) * 3;
                        mesh.normals.emplace_back(attrib.normals[n], attrib.normals[n + 1], attrib.normals[n + 2]);
                        anyNormal = true;
                    } else {
                        mesh.normals.emplace_back(0.0f);
                    }
                    if (idx.texcoord_index >= 0) {
                        const usize t = static_cast<usize>(idx.texcoord_index) * 2;
                        mesh.uvs.emplace_back(attrib.texcoords[t], attrib.texcoords[t + 1]);
                        anyUv = true;
                    } else {
                        mesh.uvs.emplace_back(0.0f);
                    }
                    sourcePosition.push_back(static_cast<u32>(idx.vertex_index));
                }
                mesh.indices.push_back(it->second);
                positionTriangles.push_back(static_cast<u32>(idx.vertex_index));
            }
        }
        sub.indexCount = static_cast<u32>(mesh.indices.size()) - sub.firstIndex;
        mesh.subMeshes.push_back(sub);
    }

    mesh.hasSourceNormals = anyNormal;
    mesh.hasSourceUvs = anyUv;
    mesh.closed = IsClosedManifold(positionTriangles);

    if (!anyNormal) {
        // Smooth, area-weighted normals accumulated per source position.
        std::vector<glm::vec3> accumulated(attrib.vertices.size() / 3, glm::vec3(0.0f));
        for (usize t = 0; t < mesh.indices.size(); t += 3) {
            const glm::vec3& a = mesh.positions[mesh.indices[t]];
            const glm::vec3& b = mesh.positions[mesh.indices[t + 1]];
            const glm::vec3& c = mesh.positions[mesh.indices[t + 2]];
            const glm::vec3 faceNormal = glm::cross(b - a, c - a); // length = 2 * area
            for (usize k = 0; k < 3; ++k) {
                accumulated[sourcePosition[mesh.indices[t + k]]] += faceNormal;
            }
        }
        for (usize v = 0; v < mesh.positions.size(); ++v) {
            const glm::vec3 n = accumulated[sourcePosition[v]];
            const f32 length = glm::length(n);
            mesh.normals[v] = length > 0.0f ? n / length : glm::vec3(0.0f, 1.0f, 0.0f);
        }
    }
    return mesh;
}

} // namespace

ObjImportResult ObjImporter::Import(std::string_view objText, std::string_view baseDirectory, IFileReader* files) {
    ObjImportResult result;
    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warning;
    std::string error;

    std::istringstream stream{std::string(objText)};
    MtlReader mtlReader(baseDirectory, files);
    const bool ok = tinyobj::LoadObj(&attrib, &shapes, &materials, &warning, &error, &stream, &mtlReader,
                                     /*triangulate=*/true, /*default_vcols_fallback=*/false);
    std::istringstream warnings(warning);
    for (std::string line; std::getline(warnings, line);) {
        if (!line.empty()) {
            result.model.warnings.push_back(line);
        }
    }
    if (!ok) {
        result.error = error.empty() ? "failed to parse OBJ" : error;
        return result;
    }

    result.model.materials.reserve(materials.size());
    for (const tinyobj::material_t& material : materials) {
        result.model.materials.push_back(ConvertMaterial(material));
    }
    for (const tinyobj::shape_t& shape : shapes) {
        if (shape.mesh.indices.empty()) {
            continue; // lines / points only
        }
        result.model.meshes.push_back(BuildMesh(attrib, shape, materials.size()));
    }
    result.success = true;
    return result;
}

} // namespace vt
