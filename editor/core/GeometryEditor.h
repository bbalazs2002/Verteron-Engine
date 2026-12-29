#pragma once

// The editor's access to curves and surfaces (docs/CurvesAndSurfaces.md chapter 6): which asset an entity
// shows (CurveRenderer, or a MeshRenderer whose mesh is a surface), the selected control points, undoable
// edits of an asset's data (before/after snapshots on the UndoStack) and the Create menu's new assets.
// Project assets are written when the project is saved (ProjectGeometry::WriteDirty); the built-in demo
// assets can be edited too, but only in memory.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "asset/AssetCatalog.h"
#include "core/UndoStack.h"
#include "geometry/curves/CurveEditing.h"
#include "geometry/curves/GeometryLibrary.h"
#include "project/ProjectGeometry.h"

namespace vt::editor {

enum class GeometryKind : u8 { Curve, Surface };

struct GeometryTarget {
    GeometryKind kind = GeometryKind::Curve;
    u32 id = 0; // curve or surface id in the library

    bool operator==(const GeometryTarget&) const = default;
};

struct PointSelection {
    Entity entity = kNullEntity;
    GeometryTarget target;
    std::vector<u32> indices; // editable points (data points of interpolated shapes)
};

class GeometryEditor {
public:
    GeometryEditor(GeometryLibrary& library, AssetCatalog& catalog, ISurfaceMeshes& meshes);
    VT_NON_COPYABLE(GeometryEditor);

    // The project's geometry (null without a project: new assets then live in memory only).
    void SetProject(ProjectGeometry* project) { m_project = project; }

    GeometryLibrary& Library() { return m_library; }
    const GeometryLibrary& Library() const { return m_library; }

    // The curve or surface `entity` shows, if any (a CurveRenderer wins over a MeshRenderer).
    std::optional<GeometryTarget> TargetOf(const World& world, Entity entity) const;
    std::optional<u32> SurfaceMesh(u32 surface) const { return m_meshes.SurfaceMesh(surface); }
    const std::string* AssetName(const GeometryTarget& target) const;
    // Saved with the project (a project file) rather than built in.
    bool IsProjectAsset(const GeometryTarget& target) const;

    // ---- Control point selection ----
    const PointSelection& Points() const { return m_points; }
    void SelectPoint(Entity entity, const GeometryTarget& target, u32 index, bool additive);
    void ClearPoints() { m_points = {}; }
    // Drops the selection if it no longer matches the entity's asset or the asset's point count.
    void ValidatePoints(const World& world, Entity primary);

    // ---- Edits (undoable) ----
    // Commands that set an asset's data; `continuous` ones (drags) merge until the undo stack breaks the merge.
    std::unique_ptr<IUndoableCommand> MakeCurveEdit(u32 curve, CurveData after, std::string name, bool continuous);
    std::unique_ptr<IUndoableCommand> MakeSurfaceEdit(u32 surface, SurfaceData after, std::string name, bool continuous);
    // Used by the commands: replaces the data and marks the project file dirty.
    bool ApplyCurve(u32 curve, const CurveData& data);
    bool ApplySurface(u32 surface, const SurfaceData& data);

    // ---- New assets ----
    // A new curve or surface asset ("assets/curves/Curve N.vtcurve", "assets/surfaces/Surface N.vtsurface");
    // returns the curve id or the surface's mesh primitive, 0 / nullopt on failure.
    u32 CreateCurve(CurveData data);
    std::optional<u32> CreateSurfaceMesh(SurfaceData data);

    // Revision of the asset contents (bumps on every applied edit), for redraws.
    u64 Revision() const { return m_library.Revision(); }

private:
    std::string FreeMemoryName(const char* stem, bool curve) const;

    GeometryLibrary& m_library;
    AssetCatalog& m_catalog;
    ISurfaceMeshes& m_meshes;
    ProjectGeometry* m_project = nullptr;
    PointSelection m_points;
};

} // namespace vt::editor
