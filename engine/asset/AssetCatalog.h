#pragma once

// Names of the assets components refer to (mesh primitives, materials, curves, animation clips) and the models that can be
// instantiated.
// The editor's inspector shows pickers from it and the Content Browser lists it; the owner of the GPU
// data (the application) fills it in and releases the models.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"
#include "scene/ModelInstance.h"
#include "scene/SceneSerializer.h"

namespace vt {

// Mesh and material names double as the stable asset names of scene files (AssetNameResolver): they
// must be unique within their kind, e.g. "assets/rock/Rock.0".
class AssetCatalog final : public AssetNameResolver {
public:
    struct Entry {
        u32 id;
        std::string name;
    };
    struct Model {
        std::string name;
        std::string source; // e.g. "/assets/column.obj"
        GpuModel model;     // owned by the application (released through its ModelUploader)
    };
    // A ready-made renderable (mesh + material), e.g. the primitive shapes.
    struct Prototype {
        std::string name;
        u32 mesh;
        u32 material;
    };

    void SetMeshName(u32 primitive, std::string name) { Set(m_meshes, primitive, std::move(name)); }
    void SetMaterialName(u32 material, std::string name) { Set(m_materials, material, std::move(name)); }
    std::string_view MeshName(u32 primitive) const { return Find(m_meshes, primitive); }
    std::string_view MaterialName(u32 material) const { return Find(m_materials, material); }
    std::optional<u32> FindMesh(std::string_view name) const { return FindByName(m_meshes, name); }
    std::optional<u32> FindMaterial(std::string_view name) const { return FindByName(m_materials, name); }
    const std::vector<Entry>& Meshes() const { return m_meshes; }
    const std::vector<Entry>& Materials() const { return m_materials; }

    void RemoveMeshName(u32 primitive) { std::erase_if(m_meshes, [&](const Entry& e) { return e.id == primitive; }); }
    void RemoveMaterialName(u32 material) { std::erase_if(m_materials, [&](const Entry& e) { return e.id == material; }); }

    void AddModel(Model model) { m_models.push_back(std::move(model)); }
    std::vector<Model>& Models() { return m_models; }
    const std::vector<Model>& Models() const { return m_models; }

    void AddPrototype(Prototype prototype) { m_prototypes.push_back(std::move(prototype)); }
    const std::vector<Prototype>& Prototypes() const { return m_prototypes; }

    // Curves (GeometryLibrary ids, 0 = none), e.g. "assets/track/Main.vtcurve".
    void SetCurveName(u32 curve, std::string name) { Set(m_curves, curve, std::move(name)); }
    std::string_view CurveName(u32 curve) const { return Find(m_curves, curve); }
    std::optional<u32> FindCurve(std::string_view name) const { return FindByName(m_curves, name); }
    const std::vector<Entry>& Curves() const { return m_curves; }
    void RemoveCurveName(u32 curve) { std::erase_if(m_curves, [&](const Entry& e) { return e.id == curve; }); }

    // Animation clips (AnimationLibrary ids, 0 = none), e.g. "assets/animations/Door.vtanim".
    void SetAnimationName(u32 clip, std::string name) { Set(m_animations, clip, std::move(name)); }
    std::string_view AnimationName(u32 clip) const { return Find(m_animations, clip); }
    std::optional<u32> FindAnimation(std::string_view name) const { return FindByName(m_animations, name); }
    const std::vector<Entry>& Animations() const { return m_animations; }
    void RemoveAnimationName(u32 clip) { std::erase_if(m_animations, [&](const Entry& e) { return e.id == clip; }); }

    // The entries of any kind (the inspector's asset pickers).
    const std::vector<Entry>& Entries(AssetKind kind) const {
        static const std::vector<Entry> none;
        switch (kind) {
        case AssetKind::Mesh: return m_meshes;
        case AssetKind::Material: return m_materials;
        case AssetKind::Curve: return m_curves;
        case AssetKind::Animation: return m_animations;
        case AssetKind::None: break;
        }
        return none;
    }

    std::string_view AssetName(AssetKind kind, u32 id) const override { return Find(Entries(kind), id); }
    std::optional<u32> FindAsset(AssetKind kind, std::string_view name) const override {
        return FindByName(Entries(kind), name);
    }

    void Clear() {
        m_meshes.clear();
        m_materials.clear();
        m_curves.clear();
        m_animations.clear();
        m_models.clear();
        m_prototypes.clear();
    }

private:
    static std::optional<u32> FindByName(const std::vector<Entry>& list, std::string_view name) {
        for (const Entry& entry : list) {
            if (entry.name == name) {
                return entry.id;
            }
        }
        return std::nullopt;
    }
    static void Set(std::vector<Entry>& list, u32 id, std::string name) {
        for (Entry& entry : list) {
            if (entry.id == id) {
                entry.name = std::move(name);
                return;
            }
        }
        list.push_back({id, std::move(name)});
    }
    static std::string_view Find(const std::vector<Entry>& list, u32 id) {
        for (const Entry& entry : list) {
            if (entry.id == id) {
                return entry.name;
            }
        }
        return {};
    }

    std::vector<Entry> m_meshes;
    std::vector<Entry> m_materials;
    std::vector<Entry> m_curves;
    std::vector<Entry> m_animations;
    std::vector<Model> m_models;
    std::vector<Prototype> m_prototypes;
};

} // namespace vt
