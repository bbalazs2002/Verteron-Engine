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
static_assert(sizeof(CurveRenderer) == 24 && alignof(CurveRenderer) == 4, "game code sees vt::CurveRenderer with this layout (sdk.h)");

// Hides the node from drawing; it still exists for transforms, game code and (later) collisions. The
// editor's Edit mode skips `hiddenInEditor` nodes (the Outliner's eye); the game (Play mode, exported games)
// skips `hiddenInGame` nodes, e.g. an invisible wall. Each flag applies to this node only (the editor sets the
// eye on a whole subtree).
struct Visibility {
    bool hiddenInEditor = false;
    bool hiddenInGame = false;
};

// Which flag of Visibility applies: the editor's view while editing, or the game's.
enum class VisibilityView : u8 { Editor, Game };

inline bool IsHidden(const Visibility* visibility, VisibilityView view) {
    return visibility != nullptr && (view == VisibilityView::Editor ? visibility->hiddenInEditor : visibility->hiddenInGame);
}

// A profile swept along a curve (geometry/curves/CurveSweep.h): the engine builds the mesh (rings = the
// curve's sample count) and keeps the node's MeshRenderer pointing at it with `material`.
struct CurveSweep {
    u32 curve = 0;
    u32 profile = 0;  // SweepProfile: 0 circle, 1 rectangle
    f32 width = 0.3f; // profile size across the curve (along the frame's binormal)
    f32 height = 0.3f; // along the frame's normal ("up")
    u32 segments = 12; // circle: points around the profile
    f32 uvScale = 1.0f; // texture repeats per unit
    u32 material = 0;
};
static_assert(sizeof(CurveSweep) == 28 && alignof(CurveSweep) == 4, "game code sees vt::CurveSweep with this layout (sdk.h)");

// Moves the node along a curve at constant speed (by arc length). The curve's space is the node's parent
// space: make the node a child of the entity that shows the curve, or keep both at the same place.
// `distance` advances by `speed` per second; at the end it wraps (`loop`, or a closed curve) or stops.
// `orient` turns the node's -Z axis along the curve (+Y as up), like a camera on a rail.
struct PathFollower {
    u32 curve = 0;
    f32 speed = 2.0f;    // units per second (negative: backwards)
    f32 distance = 0.0f; // current arc length from the start
    bool loop = true;
    bool orient = true;
};
static_assert(sizeof(PathFollower) == 16 && alignof(PathFollower) == 4, "game code sees vt::PathFollower with this layout (sdk.h)");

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

enum class LightType : u32 { Directional = 0, Point = 1, Spot = 2, Ambient = 3 };

// A light source at its node's world position. Directional and spot lights shine along the node's -Z axis.
// Ambient lights light everything evenly from all directions (color * intensity, no position, no shadows); the
// scene's ambient lights add up, and a scene without any gets a faint default (SceneAmbient, LightSync.h).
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
// Game code sees these with the same layouts (sdk.h).
static_assert(sizeof(Light) == 40 && alignof(Light) == 4, "vt::Light layout is part of the SDK");
static_assert(sizeof(MeshRenderer) == 12 && alignof(MeshRenderer) == 4, "vt::MeshRenderer layout is part of the SDK");
static_assert(sizeof(Visibility) == 2 && alignof(Visibility) == 1, "vt::Visibility layout is part of the SDK");
static_assert(sizeof(Spin) == 16 && alignof(Spin) == 4, "vt::Spin layout is part of the SDK");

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
// Registers every component above, the physics components (physics/PhysicsComponents.h), the Animator
// (animation/AnimationComponents.h) and the UI components (ui/UiComponents.h): the editor and the player know
// the same scene types.
void RegisterSceneComponents(ComponentRegistry& registry);

} // namespace vt

VT_COMPONENT(vt::LocalTransform, 1, VT_FIELD(position), VT_FIELD(rotation), VT_FIELD(scale));
VT_COMPONENT(vt::Parent, 1, VT_FIELD(entity));
VT_COMPONENT(vt::CurveRenderer, 1, VT_FIELD(curve, vt::AssetRef(vt::AssetKind::Curve)), VT_FIELD(color, vt::Color()),
             VT_FIELD(widthPixels, vt::Range(0.5f, 64.0f)), VT_FIELD(depthTest), VT_FIELD(visibleInGame));
VT_COMPONENT(vt::CurveSweep, 1, VT_FIELD(curve, vt::AssetRef(vt::AssetKind::Curve)),
             VT_FIELD(profile, vt::EnumNames("Circle\0Rectangle\0")), VT_FIELD(width, vt::Range(0.001f, 100.0f)),
             VT_FIELD(height, vt::Range(0.001f, 100.0f)), VT_FIELD(segments, vt::Range(3.0f, 64.0f)),
             VT_FIELD(uvScale, vt::Range(0.0f, 100.0f)), VT_FIELD(material, vt::AssetRef(vt::AssetKind::Material)));
VT_COMPONENT(vt::PathFollower, 1, VT_FIELD(curve, vt::AssetRef(vt::AssetKind::Curve)),
             VT_FIELD(speed, vt::Range(-1000.0f, 1000.0f)), VT_FIELD(distance), VT_FIELD(loop), VT_FIELD(orient));
VT_COMPONENT(vt::MeshRenderer, 2, VT_FIELD(mesh, vt::AssetRef(vt::AssetKind::Mesh)),
             VT_FIELD(material, vt::AssetRef(vt::AssetKind::Material)), VT_FIELD(castShadows));
VT_COMPONENT(vt::Light, 2, VT_FIELD(type, vt::EnumNames("Directional\0Point\0Spot\0Ambient\0")),
             VT_FIELD(color, vt::Color()), VT_FIELD(intensity, vt::Range(0.0f, 1000.0f)),
             VT_FIELD(range, vt::Range(0.0f, 10000.0f)), VT_FIELD(innerConeDegrees, vt::Range(0.0f, 89.0f)),
             VT_FIELD(outerConeDegrees, vt::Range(0.0f, 89.0f)), VT_FIELD(castShadows),
             VT_FIELD(shadowBias, vt::Range(0.0f, 10.0f)));
VT_COMPONENT(vt::Name, 1, VT_FIELD(value));
VT_COMPONENT(vt::Visibility, 1, VT_FIELD(hiddenInEditor), VT_FIELD(hiddenInGame));
VT_COMPONENT(vt::Spin, 1, VT_FIELD(axis), VT_FIELD(radiansPerSecond, vt::Range(-20.0f, 20.0f)));
VT_COMPONENT(vt::Camera, 1, VT_FIELD(fovDegrees, vt::Range(5.0f, 150.0f)), VT_FIELD(nearPlane, vt::Range(0.001f, 100.0f)),
             VT_FIELD(farPlane, vt::Range(0.01f, 100000.0f)), VT_FIELD(active));
