#pragma once

// Asset upload path for imported models (ObjImporter -> GPU): meshes into the mesh pool, materials into
// the material table, and every material height map (MTL `disp`) decoded, resampled to the cone map
// layer size and turned into a cone map layer, so relief materials work straight from the file.

#include <string>
#include <string_view>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "asset/FileReader.h"
#include "asset/ObjImporter.h"
#include "gpu/ConemapLibrary.h"
#include "gpu/GpuMeshPool.h"
#include "render/MaterialTable.h"
#include "scene/ModelInstance.h"

namespace vt {

struct ModelUploadSettings {
    u32 coneStepSteps = 24;     // steps per pixel for ConeStep relief
    u32 linearSearchSteps = 32; // steps per pixel for LinearSearch relief
    bool tileableHeightMaps = true; // height maps repeat (uv outside 0..1)
};

struct ModelUploadResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings; // e.g. a height map that could not be read (material stays flat)
    GpuModel model;
};

class ModelUploader {
public:
    ModelUploader(GpuMeshPool& meshes, MaterialTable& materials, ConemapLibrary& conemaps)
        : m_meshes(meshes), m_materials(materials), m_conemaps(conemaps) {}

    // Height maps are read through `files` relative to `baseDirectory` (null `files`: no relief). Cone map
    // generation is recorded into `encoder`; submit it before the model is drawn. On failure everything
    // already uploaded is released again.
    ModelUploadResult Upload(const ImportedModel& model, std::string_view baseDirectory, IFileReader* files,
                             const wgpu::CommandEncoder& encoder, const ModelUploadSettings& settings = {});
    // Frees the model's GPU data; no instance may reference it any more.
    void Release(GpuModel& model);

private:
    GpuMeshPool& m_meshes;
    MaterialTable& m_materials;
    ConemapLibrary& m_conemaps;
};

} // namespace vt
