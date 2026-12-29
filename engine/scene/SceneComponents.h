#pragma once

// Components of the renderable scene. These are CPU-authoritative (Architecture 5.3): game logic writes
// them, SceneSync uploads the changes, and the GPU derives everything else (world matrices, visibility).

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include "core/reflection/Reflection.h"
#include "ecs/Entity.h"

namespace vt {

// Display name (Outliner, logs). Optional: unnamed entities show their id.
struct Name {
    FixedString<64> value;
};

// Rotates the node's LocalTransform about `axis` (local) at a constant rate: a built-in gameplay system
// (scene/Animation.h). In the editor it runs in Play mode only.
struct Spin {
    glm::vec3 axis{0.0f, 1.0f, 0.0f};
    f32 radiansPerSecond = 1.0f;
};

// Draws a curve asset (GeometryLibrary id; 0 = none) as a line of constant pixel width, in the node's space.
// The editor always shows it (except in the game view); the game only when visibleInGame is set.
struct CurveRenderer {
    u32 curve = 0;
    glm::vec3 color{1.0f, 0.62f, 0.1f}; // linear
    f32 widthPixels = 3.0f;
    bool depthTest = true;     // hidden behind scene geometry
    bool visibleInGame = false;
};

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
    bool castShadows = true; // rendered into shadow maps
};

enum class LightType : u32 { Directional = 0, Point = 1, Spot = 2 };

// A light source at its node's world position. Directional and spot lights shine along the node's -Z axis.
struct Light {
    u32 type = static_cast<u32>(LightType::Point); // LightType
    glm::vec3 color{1.0f};                          // linear
    f32 intensity = 1.0f;
    f32 range = 10.0f;                              // point/spot: distance where the light fades to zero
    f32 innerConeDegrees = 20.0f;                   // spot: full intensity inside
    f32 outerConeDegrees = 30.0f;                   // spot: zero outside
    bool castShadows = false;                       // directional and spot lights
    f32 shadowBias = 1.5f;                          // in shadow-map texels (slope-scaled in the shader)
};

// The view a game is rendered from (scene/CameraView.h): the active camera with the lowest entity index
// looks along its node's -Z axis (like lights), with +Y up. The node's scale does not affect the view.
struct Camera {
    f32 fovDegrees = 60.0f; // vertical field of view
    f32 nearPlane = 0.1f;
    f32 farPlane = 500.0f;
    bool active = true;
};
static_assert(sizeof(Camera) == 16 && alignof(Camera) == 4, "game code sees vt::Camera with this layout (sdk.h)");

class ComponentRegistry;
// Registers every component above (the editor and the player know the same scene types).
void RegisterSceneComponents(ComponentRegistry& registry);

} // namespace vt

VT_COMPONENT(vt::LocalTransform, 1, VT_FIELD(position), VT_FIELD(rotation), VT_FIELD(scale));
VT_COMPONENT(vt::Parent, 1, VT_FIELD(entity));
VT_COMPONENT(vt::CurveRenderer, 1, VT_FIELD(curve, vt::AssetRef(vt::AssetKind::Curve)), VT_FIELD(color, vt::Color()),
             VT_FIELD(widthPixels, vt::Range(0.5f, 64.0f)), VT_FIELD(depthTest), VT_FIELD(visibleInGame));
VT_COMPONENT(vt::MeshRenderer, 2, VT_FIELD(mesh, vt::AssetRef(vt::AssetKind::Mesh)),
             VT_FIELD(material, vt::AssetRef(vt::AssetKind::Material)), VT_FIELD(castShadows));
VT_COMPONENT(vt::Light, 2, VT_FIELD(type, vt::EnumNames("Directional\0Point\0Spot\0")),
             VT_FIELD(color, vt::Color()), VT_FIELD(intensity, vt::Range(0.0f, 1000.0f)),
             VT_FIELD(range, vt::Range(0.0f, 10000.0f)), VT_FIELD(innerConeDegrees, vt::Range(0.0f, 89.0f)),
             VT_FIELD(outerConeDegrees, vt::Range(0.0f, 89.0f)), VT_FIELD(castShadows),
             VT_FIELD(shadowBias, vt::Range(0.0f, 10.0f)));
VT_COMPONENT(vt::Name, 1, VT_FIELD(value));
VT_COMPONENT(vt::Spin, 1, VT_FIELD(axis), VT_FIELD(radiansPerSecond, vt::Range(-20.0f, 20.0f)));
VT_COMPONENT(vt::Camera, 1, VT_FIELD(fovDegrees, vt::Range(5.0f, 150.0f)), VT_FIELD(nearPlane, vt::Range(0.001f, 100.0f)),
             VT_FIELD(farPlane, vt::Range(0.01f, 100000.0f)), VT_FIELD(active));
