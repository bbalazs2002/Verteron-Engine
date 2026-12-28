#pragma once

// The models of a project (the editor's working copy, an exported game): every OBJ file under <root>/assets
// is imported (with its MTL and height maps), uploaded to the GPU and added to the catalog under stable
// names derived from its path ("assets/rock/Rock.0" for meshes, "assets/rock/Granite" for materials), which
// scene files refer to. A changed OBJ (or a changed MTL/texture next to it) is imported again and the
// scene's renderers are moved over to the new GPU data by name before the old data is released.

#include <string>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "asset/AssetCatalog.h"
#include "ecs/World.h"
#include "gpu/GpuResources.h"
#include "gpu/ModelUploader.h"

namespace vt {

struct ProjectAssetsResult {
    std::vector<std::string> loaded; // project paths of the (re)imported OBJ files
    std::vector<std::string> failed;
    bool remapped = false; // renderers in the scene were moved to new GPU data (undo history is stale)
};

class ProjectAssets {
public:
    ProjectAssets(GpuResources& resources, const wgpu::Device& device, ModelUploader& uploader, AssetCatalog& catalog,
                  std::string root);
    ~ProjectAssets();
    VT_NON_COPYABLE(ProjectAssets);

    // Imports every OBJ under assets/ that is not loaded yet.
    ProjectAssetsResult LoadAll(World& world);
    // Reacts to changed project paths: new or changed OBJ files, and OBJ files next to changed MTL/images.
    ProjectAssetsResult Update(World& world, const std::vector<std::string>& changedPaths);
    // Releases every project model (the working copy is about to be replaced).
    void ReleaseAll();

private:
    bool Import(World& world, const std::string& path, ProjectAssetsResult& result);

    GpuResources& m_resources;
    wgpu::Device m_device;
    ModelUploader& m_uploader;
    AssetCatalog& m_catalog;
    std::string m_root;
};

} // namespace vt
