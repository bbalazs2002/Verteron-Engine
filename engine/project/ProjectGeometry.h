#pragma once

// The curves and surfaces of a project (docs/CurvesAndSurfaces.md 4.2): every .vtcurve and .vtsurface file
// under <root>/assets is read into the GeometryLibrary and named in the catalog by its project path
// ("assets/track/Main.vtcurve" as a curve, "assets/hills/Hill.vtsurface" as a mesh). A changed file is
// read again in place: the ids stay, so scene references keep working; a deleted file is removed.
// GPU-independent: the surface meshes come from an ISurfaceMeshes (GpuGeometry in the engine).
//
// The editor creates and edits project geometry in memory (Create, MarkDirty) and writes the changed
// files when the project is saved (WriteDirty), like the scene file.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "asset/AssetCatalog.h"
#include "geometry/curves/GeometryLibrary.h"

namespace vt {

class ISurfaceMeshes {
public:
    virtual ~ISurfaceMeshes() = default;
    // Brings the meshes up to date with the library (allocates the meshes of new surfaces).
    virtual void SyncGeometry(const GeometryLibrary& library) = 0;
    // The mesh primitive of a surface (MeshRenderer::mesh).
    virtual std::optional<u32> SurfaceMesh(u32 surface) const = 0;
};

struct ProjectGeometryResult {
    std::vector<std::string> loaded;  // project paths read (new or changed)
    std::vector<std::string> failed;
    std::vector<std::string> removed;
};

class ProjectGeometry {
public:
    ProjectGeometry(GeometryLibrary& library, ISurfaceMeshes& meshes, AssetCatalog& catalog, std::string root);
    ~ProjectGeometry();
    VT_NON_COPYABLE(ProjectGeometry);

    ProjectGeometryResult LoadAll();
    // Reacts to changed project paths (new, changed or deleted curve and surface files).
    ProjectGeometryResult Update(const std::vector<std::string>& changedPaths);
    // Removes every project curve and surface (the working copy is about to be replaced).
    void ReleaseAll();

    // ---- Editing ----
    // A new curve or surface named `path` (not yet written; see WriteDirty). Returns its id, 0 on failure.
    u32 CreateCurve(const std::string& path, CurveData data);
    u32 CreateSurface(const std::string& path, SurfaceData data);
    // A free project path "<stem> N<extension>" (N = 1, 2, ...) not used by a file or an asset.
    std::string FreePath(const std::string& stem, std::string_view extension) const;
    bool Owns(const std::string& path) const;
    // The asset named `path` changed in memory: it is written by the next WriteDirty.
    void MarkDirty(const std::string& path);
    bool HasDirty() const { return !m_dirty.empty(); }
    // Writes the changed curves and surfaces; returns the project paths written. A failed write keeps the
    // file dirty and lands in `failed` if given.
    std::vector<std::string> WriteDirty(std::vector<std::string>* failed = nullptr);

    static bool IsGeometryFile(const std::string& path);

private:
    void Load(const std::string& path, ProjectGeometryResult& result);
    void Remove(const std::string& path, ProjectGeometryResult& result);
    void Publish(); // syncs the meshes and names the surfaces' meshes

    GeometryLibrary& m_library;
    ISurfaceMeshes& m_meshes;
    AssetCatalog& m_catalog;
    std::string m_root;
    std::vector<std::string> m_paths; // the project files currently loaded (or created)
    std::vector<std::string> m_dirty; // changed in memory since the last write
};

} // namespace vt
