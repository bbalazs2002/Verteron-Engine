#pragma once

// Components of the physics scene (Architecture 6.4). An entity with a Collider (and a LocalTransform)
// takes part in the simulation; without a RigidBody it is static. The physics scene reads them when the
// game starts and whenever they change, and writes the poses of moving bodies back to LocalTransform.

#include <glm/vec3.hpp>

#include "core/reflection/Reflection.h"

namespace vt {

enum class BodyMotion : u32 { Static = 0, Kinematic = 1, Dynamic = 2 };

// How the body moves. Dynamic: forces, gravity and contacts move it, its node follows. Kinematic: the node
// moves it (game code, path followers) and it pushes dynamic bodies. Static: never moves.
struct RigidBody {
    u32 motion = static_cast<u32>(BodyMotion::Dynamic); // BodyMotion
    f32 mass = 1.0f;            // kg, dynamic bodies
    f32 friction = 0.5f;
    f32 restitution = 0.0f;     // bounciness (0..1)
    f32 linearDamping = 0.05f;
    f32 angularDamping = 0.05f;
    f32 gravityScale = 1.0f;
    bool continuous = false;    // continuous collision detection: fast bodies do not pass through thin ones
    bool allowSleeping = true;  // a body at rest stops simulating until something touches it
    bool lockRotation = false;  // dynamic bodies: contacts and torques never turn it (characters stay upright)
    friend bool operator==(const RigidBody&, const RigidBody&) = default;
};
static_assert(sizeof(RigidBody) == 32 && alignof(RigidBody) == 4, "game code sees vt::RigidBody with this layout (sdk.h)");

enum class ColliderShape : u32 { Box = 0, Sphere = 1, Capsule = 2 };

// The collision shape in the node's space: the node's world scale stretches it (taken when the body is
// made; a scale change rebuilds it). A trigger reports contacts but does not push anything.
struct Collider {
    u32 shape = static_cast<u32>(ColliderShape::Box); // ColliderShape
    glm::vec3 size{1.0f};          // box: edge lengths
    f32 radius = 0.5f;             // sphere and capsule
    f32 height = 1.0f;             // capsule: length of the straight part, along the node's Y axis
    glm::vec3 offset{0.0f};        // shape centre relative to the node
    bool trigger = false;
    friend bool operator==(const Collider&, const Collider&) = default;
};
static_assert(sizeof(Collider) == 40 && alignof(Collider) == 4, "game code sees vt::Collider with this layout (sdk.h)");

class ComponentRegistry;
void RegisterPhysicsComponents(ComponentRegistry& registry);

} // namespace vt

VT_COMPONENT(vt::RigidBody, 1, VT_FIELD(motion, vt::EnumNames("Static\0Kinematic\0Dynamic\0")),
             VT_FIELD(mass, vt::Range(0.001f, 100000.0f)), VT_FIELD(friction, vt::Range(0.0f, 2.0f)),
             VT_FIELD(restitution, vt::Range(0.0f, 1.0f)), VT_FIELD(linearDamping, vt::Range(0.0f, 10.0f)),
             VT_FIELD(angularDamping, vt::Range(0.0f, 10.0f)), VT_FIELD(gravityScale, vt::Range(-10.0f, 10.0f)),
             VT_FIELD(continuous), VT_FIELD(allowSleeping), VT_FIELD(lockRotation));
VT_COMPONENT(vt::Collider, 1, VT_FIELD(shape, vt::EnumNames("Box\0Sphere\0Capsule\0")),
             VT_FIELD(size), VT_FIELD(radius, vt::Range(0.001f, 10000.0f)),
             VT_FIELD(height, vt::Range(0.0f, 10000.0f)), VT_FIELD(offset), VT_FIELD(trigger));
