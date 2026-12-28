#pragma once

// A model whose meshes, materials and relief maps live on the GPU (see engine/gpu/ModelUploader.h), and
// its instantiation into the ECS: a root node with one child per part (submesh). Many instances share the
// same GPU data; the uploader's ReleaseModel frees it once no instance is left.

#include <string>
#include <vector>

#include "ecs/World.h"
#include "scene/SceneComponents.h"

namespace vt {

struct GpuModel {
    struct Part {
        std::string name; // source mesh name
        u32 primitive = 0; // MeshRenderer::mesh
        u32 material = 0;  // MaterialTable id
    };
    std::vector<u32> meshes;       // GpuMeshPool mesh ids (owned)
    std::vector<u32> materials;    // MaterialTable ids (owned)
    std::vector<u32> reliefLayers; // ConemapLibrary layers (owned)
    std::vector<Part> parts;
};

struct ModelInstanceOptions {
    LocalTransform transform{};
    Entity parent = kNullEntity;
    bool castShadows = true;
};

// Creates the instance and returns its root entity (destroy the root and its children to remove it).
Entity InstantiateModel(World& world, const GpuModel& model, const ModelInstanceOptions& options = {});

} // namespace vt
