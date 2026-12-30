#pragma once

// What game code and gameplay systems see of the physics simulation (Architecture 6.4): queries, forces and
// the contacts of the last step, addressed by entity. The implementation (PhysicsScene, Jolt) stays behind
// this interface, so the SDK does not depend on the physics engine.

#include <optional>
#include <span>

#include <glm/vec3.hpp>

#include "ecs/Entity.h"

namespace vt {

struct RayHit {
    Entity entity;
    glm::vec3 point{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    f32 distance = 0.0f;
};

enum class ContactEventKind : u32 { Begin = 0, End = 1 };

// Two bodies started or stopped touching during the last update. `point` and `normal` (from a to b) are
// set for Begin only.
struct ContactEvent {
    ContactEventKind kind = ContactEventKind::Begin;
    Entity a;
    Entity b;
    glm::vec3 point{0.0f};
    glm::vec3 normal{0.0f};
};

class IPhysicsWorld {
public:
    virtual ~IPhysicsWorld() = default;

    // The closest non-trigger body along the ray (`direction` need not be unit length).
    virtual std::optional<RayHit> Raycast(const glm::vec3& origin, const glm::vec3& direction, f32 maxDistance) const = 0;
    // Contacts that began or ended during the last update.
    virtual std::span<const ContactEvent> Contacts() const = 0;

    // Dynamic bodies only; false if the entity has no dynamic body. Forces and torques act during the next
    // physics step; impulses and velocities apply at once.
    virtual bool AddForce(Entity entity, const glm::vec3& force) = 0;
    virtual bool AddTorque(Entity entity, const glm::vec3& torque) = 0;
    virtual bool AddImpulse(Entity entity, const glm::vec3& impulse) = 0;
    virtual bool SetLinearVelocity(Entity entity, const glm::vec3& velocity) = 0;
    virtual bool SetAngularVelocity(Entity entity, const glm::vec3& velocity) = 0;
    // Any body; nothing for entities without one.
    virtual std::optional<glm::vec3> LinearVelocity(Entity entity) const = 0;
    virtual std::optional<glm::vec3> AngularVelocity(Entity entity) const = 0;

    virtual glm::vec3 Gravity() const = 0;
    virtual void SetGravity(const glm::vec3& gravity) = 0;
};

} // namespace vt
