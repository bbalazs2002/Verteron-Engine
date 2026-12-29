#include "core/GeometryEditor.h"

#include <algorithm>

#include "core/Format.h"
#include "core/Log.h"
#include "geometry/curves/CurveFile.h"
#include "scene/SceneComponents.h"

namespace vt::editor {
namespace {

// Sets a curve's or surface's data; merges continuous edits of the same asset (one undo per drag).
template <typename Data>
class SetGeometryCommand final : public IUndoableCommand {
public:
    SetGeometryCommand(GeometryEditor& editor, u32 id, Data before, Data after, std::string name, bool continuous)
        : m_editor(editor), m_id(id), m_before(std::move(before)), m_after(std::move(after)), m_name(std::move(name)),
          m_continuous(continuous) {}

    std::string_view Name() const override { return m_name; }
    void Execute(CommandContext&) override { Apply(m_after); }
    void Undo(CommandContext&) override { Apply(m_before); }
    bool MergeWith(const IUndoableCommand& next) override {
        const auto* other = dynamic_cast<const SetGeometryCommand*>(&next);
        if (other == nullptr || !m_continuous || !other->m_continuous || other->m_id != m_id) {
            return false;
        }
        m_after = other->m_after;
        return true;
    }

private:
    void Apply(const Data& data) {
        if constexpr (std::is_same_v<Data, CurveData>) {
            m_editor.ApplyCurve(m_id, data);
        } else {
            m_editor.ApplySurface(m_id, data);
        }
    }

    GeometryEditor& m_editor;
    u32 m_id;
    Data m_before;
    Data m_after;
    std::string m_name;
    bool m_continuous;
};

usize EditableCount(const GeometryLibrary& library, const GeometryTarget& target) {
    if (target.kind == GeometryKind::Curve) {
        const CurveAsset* curve = library.Curve(target.id);
        return curve == nullptr ? 0 : EditablePoints(curve->data).size();
    }
    const SurfaceAsset* surface = library.Surface(target.id);
    return surface == nullptr ? 0 : EditablePoints(surface->data).size();
}

} // namespace

GeometryEditor::GeometryEditor(GeometryLibrary& library, AssetCatalog& catalog, ISurfaceMeshes& meshes)
    : m_library(library), m_catalog(catalog), m_meshes(meshes) {}

std::optional<GeometryTarget> GeometryEditor::TargetOf(const World& world, Entity entity) const {
    if (!world.IsAlive(entity)) {
        return std::nullopt;
    }
    if (const CurveRenderer* renderer = world.GetConst<CurveRenderer>(entity); renderer && m_library.Curve(renderer->curve)) {
        return GeometryTarget{GeometryKind::Curve, renderer->curve};
    }
    if (const MeshRenderer* renderer = world.GetConst<MeshRenderer>(entity)) {
        for (const u32 id : m_library.SurfaceIds()) {
            if (m_meshes.SurfaceMesh(id) == renderer->mesh) {
                return GeometryTarget{GeometryKind::Surface, id};
            }
        }
    }
    return std::nullopt;
}

const std::string* GeometryEditor::AssetName(const GeometryTarget& target) const {
    if (target.kind == GeometryKind::Curve) {
        const CurveAsset* curve = m_library.Curve(target.id);
        return curve ? &curve->name : nullptr;
    }
    const SurfaceAsset* surface = m_library.Surface(target.id);
    return surface ? &surface->name : nullptr;
}

bool GeometryEditor::IsProjectAsset(const GeometryTarget& target) const {
    const std::string* name = AssetName(target);
    return m_project != nullptr && name != nullptr && m_project->Owns(*name);
}

void GeometryEditor::SelectPoint(Entity entity, const GeometryTarget& target, u32 index, bool additive) {
    if (m_points.entity != entity || !(m_points.target == target)) {
        m_points = {entity, target, {}};
    }
    auto it = std::find(m_points.indices.begin(), m_points.indices.end(), index);
    if (!additive) {
        m_points.indices = {index};
    } else if (it != m_points.indices.end()) {
        m_points.indices.erase(it); // shift+click on a selected point deselects it
    } else {
        m_points.indices.push_back(index);
    }
}

void GeometryEditor::ValidatePoints(const World& world, Entity primary) {
    if (m_points.indices.empty()) {
        return;
    }
    const std::optional<GeometryTarget> target = TargetOf(world, primary);
    if (primary != m_points.entity || !target || !(*target == m_points.target)) {
        ClearPoints();
        return;
    }
    const usize count = EditableCount(m_library, *target);
    std::erase_if(m_points.indices, [count](u32 index) { return index >= count; });
}

std::unique_ptr<IUndoableCommand> GeometryEditor::MakeCurveEdit(u32 curve, CurveData after, std::string name,
                                                                bool continuous) {
    const CurveAsset* asset = m_library.Curve(curve);
    if (asset == nullptr) {
        return nullptr;
    }
    return std::make_unique<SetGeometryCommand<CurveData>>(*this, curve, asset->data, std::move(after), std::move(name),
                                                           continuous);
}

std::unique_ptr<IUndoableCommand> GeometryEditor::MakeSurfaceEdit(u32 surface, SurfaceData after, std::string name,
                                                                  bool continuous) {
    const SurfaceAsset* asset = m_library.Surface(surface);
    if (asset == nullptr) {
        return nullptr;
    }
    return std::make_unique<SetGeometryCommand<SurfaceData>>(*this, surface, asset->data, std::move(after),
                                                             std::move(name), continuous);
}

bool GeometryEditor::ApplyCurve(u32 curve, const CurveData& data) {
    if (!m_library.UpdateCurve(curve, data)) {
        return false;
    }
    if (m_project != nullptr) {
        m_project->MarkDirty(m_library.Curve(curve)->name);
    }
    return true;
}

bool GeometryEditor::ApplySurface(u32 surface, const SurfaceData& data) {
    if (!m_library.UpdateSurface(surface, data)) {
        return false;
    }
    if (m_project != nullptr) {
        m_project->MarkDirty(m_library.Surface(surface)->name);
    }
    m_meshes.SyncGeometry(m_library); // a new resolution may move the mesh (the primitive id stays)
    return true;
}

std::string GeometryEditor::FreeMemoryName(const char* stem, bool curve) const {
    for (u32 n = 1;; ++n) {
        const std::string name = Format("{} {}", stem, n);
        if (curve ? !m_library.FindCurve(name) : !m_library.FindSurface(name)) {
            return name;
        }
    }
}

u32 GeometryEditor::CreateCurve(CurveData data) {
    if (m_project != nullptr) {
        return m_project->CreateCurve(m_project->FreePath("assets/curves/Curve", kCurveExtension), std::move(data));
    }
    const std::string name = FreeMemoryName("Curve", true);
    const u32 id = m_library.AddCurve(name, std::move(data));
    if (id != 0) {
        m_catalog.SetCurveName(id, name);
    }
    return id;
}

std::optional<u32> GeometryEditor::CreateSurfaceMesh(SurfaceData data) {
    u32 id = 0;
    std::string name;
    if (m_project != nullptr) {
        name = m_project->FreePath("assets/surfaces/Surface", kSurfaceExtension);
        id = m_project->CreateSurface(name, std::move(data)); // names the mesh too
    } else {
        name = FreeMemoryName("Surface", false);
        id = m_library.AddSurface(name, std::move(data));
        m_meshes.SyncGeometry(m_library);
        if (const std::optional<u32> mesh = m_meshes.SurfaceMesh(id); id != 0 && mesh) {
            m_catalog.SetMeshName(*mesh, name);
        }
    }
    if (id == 0) {
        return std::nullopt;
    }
    return m_meshes.SurfaceMesh(id);
}

} // namespace vt::editor
