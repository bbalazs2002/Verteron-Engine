#pragma once

// Names of the GPU-resident assets (mesh primitives, materials) and the models that can be instantiated.
// The editor's inspector shows pickers from it and the Content Browser lists it; the owner of the GPU
// data (the application) fills it in and releases the models.

#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"
#include "scene/ModelInstance.h"

namespace vt {

class AssetCatalog {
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
    const std::vector<Entry>& Meshes() const { return m_meshes; }
    const std::vector<Entry>& Materials() const { return m_materials; }

    void AddModel(Model model) { m_models.push_back(std::move(model)); }
    std::vector<Model>& Models() { return m_models; }
    const std::vector<Model>& Models() const { return m_models; }

    void AddPrototype(Prototype prototype) { m_prototypes.push_back(std::move(prototype)); }
    const std::vector<Prototype>& Prototypes() const { return m_prototypes; }

    void Clear() {
        m_meshes.clear();
        m_materials.clear();
        m_models.clear();
        m_prototypes.clear();
    }

private:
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
    std::vector<Model> m_models;
    std::vector<Prototype> m_prototypes;
};

} // namespace vt
