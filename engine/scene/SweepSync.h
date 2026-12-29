#pragma once

// Keeps the meshes of CurveSweep components up to date (docs/CurvesAndSurfaces.md 4.3): a mesh is built
// when a sweep appears or its curve or settings change, and released when the sweep or its node goes.
// The node's MeshRenderer is pointed at the mesh with the sweep's material (added if missing), so the whole
// mesh path (culling, shadows, picking) draws it. The meshes are unnamed in the catalog, so a saved scene
// stores no reference to them: they are rebuilt after loading.
// GPU-independent: the meshes go through an ISweepMeshes (the mesh pool in the engine).

#include <optional>
#include <unordered_map>

#include "ecs/World.h"
#include "geometry/curves/CurveSweep.h"
#include "geometry/curves/GeometryLibrary.h"
#include "scene/SceneComponents.h"

namespace vt {

struct SweepHandle {
    u32 mesh = 0;
    u32 primitive = 0; // MeshRenderer::mesh
};

class ISweepMeshes {
public:
    virtual ~ISweepMeshes() = default;
    // Uploads `mesh`, reusing `previous` (its ids stay) if given; nullopt on failure.
    virtual std::optional<SweepHandle> UploadSweep(std::optional<SweepHandle> previous, const SweepMesh& mesh) = 0;
    virtual void ReleaseSweep(SweepHandle handle) = 0;
};

class SweepSync {
public:
    explicit SweepSync(ISweepMeshes& meshes) : m_meshes(meshes) {}
    ~SweepSync();
    VT_NON_COPYABLE(SweepSync);

    // Returns true if a mesh was built or released (the scene changed).
    bool Update(World& world, const GeometryLibrary& library);
    // Releases every mesh (before the mesh pool goes, or when the scene is replaced).
    void ReleaseAll(World* world = nullptr);
    usize Count() const { return m_states.size(); }
    std::optional<SweepHandle> HandleOf(Entity entity) const;

private:
    struct State {
        Entity entity;
        SweepHandle handle;
        u32 curve = 0;
        u32 curveVersion = 0;
        CurveSweep settings;
        bool seen = false;
    };
    static bool SameSettings(const CurveSweep& a, const CurveSweep& b);
    void Drop(World* world, State& state);

    ISweepMeshes& m_meshes;
    std::unordered_map<u64, State> m_states; // by entity (index and generation)
};

} // namespace vt
