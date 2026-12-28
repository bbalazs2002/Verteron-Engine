#include "gpu/ModelUploader.h"

#include <map>

#include "asset/ImageDecoder.h"

namespace vt {

namespace {

std::string JoinPath(std::string_view directory, std::string_view file) {
    if (directory.empty()) {
        return std::string(file);
    }
    std::string path(directory);
    if (path.back() != '/') {
        path += '/';
    }
    path += file;
    return path;
}

} // namespace

ModelUploadResult ModelUploader::Upload(const ImportedModel& model, std::string_view baseDirectory,
                                        IFileReader* files, const wgpu::CommandEncoder& encoder,
                                        const ModelUploadSettings& settings) {
    ModelUploadResult result;
    GpuModel& gpu = result.model;

    // Materials, with one cone map layer per distinct height map.
    std::map<std::string, u32, std::less<>> layers;
    for (const MaterialDesc& desc : model.materials) {
        const u32 id = m_materials.Add(desc);
        gpu.materials.push_back(id);
        if (desc.heightMap.empty() || desc.reliefMode == ReliefMode::None) {
            continue;
        }
        const u32 steps =
            desc.reliefMode == ReliefMode::LinearSearch ? settings.linearSearchSteps : settings.coneStepSteps;
        const std::string path = JoinPath(baseDirectory, desc.heightMap);
        if (const auto it = layers.find(path); it != layers.end()) {
            m_materials.SetReliefLayer(id, it->second, steps);
            continue;
        }
        const std::optional<std::string> bytes = files != nullptr ? files->ReadText(path) : std::nullopt;
        if (!bytes) {
            result.warnings.push_back("material '" + desc.name + "': height map '" + path + "' not found");
            continue;
        }
        const HeightFieldDecodeResult decoded = DecodeHeightField(*bytes);
        if (!decoded.ok) {
            result.warnings.push_back("material '" + desc.name + "': " + decoded.error);
            continue;
        }
        const u32 size = m_conemaps.LayerSize();
        const HeightField field = ResampleHeightField(decoded.field, size, size, settings.tileableHeightMaps);
        const ConemapOptions options{.conservative = true, .wrap = settings.tileableHeightMaps};
        const u32 layer = m_conemaps.Add(encoder, field.values, options);
        gpu.reliefLayers.push_back(layer);
        layers.emplace(path, layer);
        m_materials.SetReliefLayer(id, layer, steps);
    }

    // Meshes: one part per submesh.
    for (const MeshData& mesh : model.meshes) {
        const MeshUploadResult uploaded = m_meshes.AddMesh(mesh);
        if (!uploaded.ok) {
            result.error = "mesh '" + mesh.name + "': " + uploaded.error;
            Release(gpu);
            return result;
        }
        gpu.meshes.push_back(uploaded.mesh);
        for (usize i = 0; i < uploaded.primitives.size(); ++i) {
            const i32 index = uploaded.materialIndices[i];
            const bool known = index >= 0 && static_cast<usize>(index) < gpu.materials.size();
            if (index >= 0 && !known) {
                result.warnings.push_back("mesh '" + mesh.name + "': unknown material index " +
                                          std::to_string(index) + ", using the default material");
            }
            gpu.parts.push_back({mesh.name, uploaded.primitives[i], known ? gpu.materials[static_cast<usize>(index)] : 0u});
        }
    }
    result.ok = true;
    return result;
}

void ModelUploader::Release(GpuModel& model) {
    for (const u32 mesh : model.meshes) {
        m_meshes.RemoveMesh(mesh);
    }
    for (const u32 material : model.materials) {
        m_materials.Remove(material);
    }
    for (const u32 layer : model.reliefLayers) {
        m_conemaps.Remove(layer);
    }
    model = GpuModel{};
}

} // namespace vt
