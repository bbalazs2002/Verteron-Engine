#pragma once

// Components of the renderable scene. These are CPU-authoritative (Architecture 5.3): game logic writes
// them, SceneSync uploads the changes, and the GPU derives everything else (world matrices, visibility).

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include "core/reflection/Reflection.h"
#include "ecs/Entity.h"

namespace vt {

// Position, rotation and scale relative to the parent (or to the world for a root).
// Every entity with a LocalTransform is a node of the GPU scene.
struct LocalTransform {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
};

// Attaches the entity to a parent node. A parent that is missing (or has no LocalTransform) makes the
// entity a root; a parent cycle is reported and broken.
struct Parent {
    Entity entity;
};

// Draws a mesh with a material. Indices refer to the mesh pool and the material table.
struct MeshRenderer {
    u32 mesh = 0;
    u32 material = 0;
};

} // namespace vt

VT_COMPONENT(vt::LocalTransform, 1, VT_FIELD(position), VT_FIELD(rotation), VT_FIELD(scale));
VT_COMPONENT(vt::Parent, 1, VT_FIELD(entity));
VT_COMPONENT(vt::MeshRenderer, 1, VT_FIELD(mesh), VT_FIELD(material));
