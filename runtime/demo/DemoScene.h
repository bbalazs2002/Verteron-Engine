#pragma once

// The demo scene shared by the runtime and the editor: an animated hierarchy (sun, orbiting planets,
// moons), directional/spot/point lights with shadows, a cone-step-mapped brick ground, a linear-search
// pedestal and the column model loaded through the OBJ asset path. GPU assets are created once
// (CreateAssets); the entities can be rebuilt any number of times (BuildEntities).

#include "asset/AssetCatalog.h"
#include "ecs/World.h"
#include "gpu/GpuResources.h"
#include "gpu/ModelUploader.h"
#include "gpu/SceneRenderer.h"
#include "render/MaterialTable.h"

namespace vt {

struct DemoSceneOptions {
    // Reads the generated brick cone map back and compares it with the CPU reference (logs the result).
    bool verifyConemap = true;
};

class DemoScene {
public:
    // Meshes, materials, the brick cone map and the column model (embedded under /assets). Names go to the
    // catalog; the column is added as a catalog model. Returns false on failure (logged).
    bool CreateAssets(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                      MaterialTable& materials, ModelUploader& uploader, AssetCatalog& catalog,
                      const DemoSceneOptions& options = {});
    // Creates the scene's entities in `world`.
    void BuildEntities(World& world, const AssetCatalog& catalog) const;

    u32 SphereMesh() const { return m_sphere; }
    u32 BoxMesh() const { return m_box; }
    u32 DefaultMaterial() const { return m_default; }

private:
    u32 CreateBrickRelief(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                          bool verify);
    bool LoadColumn(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                    ModelUploader& uploader, AssetCatalog& catalog);

    u32 m_sphere = 0;
    u32 m_box = 0;
    u32 m_default = 0;
    u32 m_sun = 0;
    u32 m_planets[5] = {};
    u32 m_moon = 0;
    u32 m_ground = 0;
    u32 m_pedestal = 0;
};

} // namespace vt
