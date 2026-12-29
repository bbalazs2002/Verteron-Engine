#pragma once

#include <optional>

// The demo scene shared by the runtime and the editor: an animated hierarchy (sun, orbiting planets,
// moons), directional/spot/point lights with shadows, a cone-step-mapped brick ground, a linear-search
// pedestal, the column model loaded through the OBJ asset path, an interpolated B-spline surface ("Dune")
// and a closed interpolated curve drawn as a line ("Orbit Track") with a swept rail and a cube following it. GPU assets are created once
// (CreateAssets); the entities can be rebuilt any number of times (BuildEntities).

#include "asset/AssetCatalog.h"
#include "geometry/curves/GeometryLibrary.h"
#include "ecs/World.h"
#include "gpu/GpuResources.h"
#include "gpu/ModelUploader.h"
#include "gpu/SceneRenderer.h"
#include "render/MaterialTable.h"

namespace vt {

struct DemoSceneOptions {
    // Reads the generated brick cone map back and compares it with the CPU reference (logs the result).
    bool verifyConemap = true;
    // Reads the GPU-evaluated Dune surface back and compares it with the CPU reference (logs the result).
    bool verifyGeometry = true;
};

class DemoScene {
public:
    // Meshes, materials, the brick cone map and the column model (embedded under /assets). Names go to the
    // catalog; the column is added as a catalog model. Returns false on failure (logged).
    // The curve and surface go into `geometry` (named "Dune" and "Orbit Track" in the catalog).
    bool CreateAssets(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                      MaterialTable& materials, ModelUploader& uploader, AssetCatalog& catalog,
                      GeometryLibrary& geometry, const DemoSceneOptions& options = {});
    // Creates the scene's entities in `world`.
    void BuildEntities(World& world, const AssetCatalog& catalog) const;

    u32 SphereMesh() const { return m_sphere; }
    u32 BoxMesh() const { return m_box; }
    u32 DefaultMaterial() const { return m_default; }

private:
    u32 CreateBrickRelief(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                          bool verify);
    void CreateGeometry(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                        AssetCatalog& catalog, GeometryLibrary& geometry, bool verify);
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
    std::optional<u32> m_duneMesh;
    u32 m_track = 0; // curve id, 0 if it could not be made
};

} // namespace vt
