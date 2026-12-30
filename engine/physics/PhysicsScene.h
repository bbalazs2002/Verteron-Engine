#pragma once

// The physics simulation of one running game (Architecture 6.4): Jolt rigid bodies kept in step with the
// ECS. Made when the game starts (editor Play, the player) and dropped when it stops, so nothing outlives a
// play session. Each Update:
//   1. syncs the bodies with the entities that have a Collider: new ones are made, removed ones dropped,
//      changed settings or scale rebuild the body, and a node moved from outside (gizmo, game code)
//      teleports its body; kinematic bodies are driven towards their node;
//   2. steps the simulation at a fixed rate (the scene's global forces push the dynamic bodies in every step) (60 Hz, at most kMaxStepsPerUpdate steps per update);
//   3. writes the poses of moving dynamic bodies back to their LocalTransform.
// Jolt runs on the calling thread (its single-threaded job system): the game's systems and the physics
// never run at the same time.

#include <memory>

#include "ecs/World.h"
#include "physics/IPhysicsWorld.h"
#include "physics/ScenePhysics.h"

namespace vt {

struct PhysicsSettings {
    glm::vec3 gravity{0.0f, -9.81f, 0.0f};
    f32 stepSeconds = 1.0f / 60.0f;
    u32 maxBodies = 16384;
};

struct PhysicsStats {
    u32 bodies = 0;
    u32 activeBodies = 0;
    u32 stepsLastUpdate = 0;
};

class PhysicsScene final : public IPhysicsWorld {
public:
    static constexpr u32 kMaxStepsPerUpdate = 4;

    explicit PhysicsScene(const PhysicsSettings& settings = {});
    ~PhysicsScene() override;
    PhysicsScene(const PhysicsScene&) = delete;
    PhysicsScene& operator=(const PhysicsScene&) = delete;

    // Syncs, steps for `deltaSeconds` (carrying the remainder to the next update) and writes back.
    void Update(World& world, f32 deltaSeconds);
    // Only the sync (no time passes): bodies exist for queries before the first step.
    void Sync(World& world);
    PhysicsStats Stats() const;
    // The scene's physics settings: sets the gravity and the global forces applied to every dynamic body in each
    // step (the game code's SetGravity overrides the gravity until the next call).
    void SetScenePhysics(const ScenePhysics& physics);

    std::optional<RayHit> Raycast(const glm::vec3& origin, const glm::vec3& direction, f32 maxDistance) const override;
    std::span<const ContactEvent> Contacts() const override;
    bool AddForce(Entity entity, const glm::vec3& force) override;
    bool AddTorque(Entity entity, const glm::vec3& torque) override;
    bool AddImpulse(Entity entity, const glm::vec3& impulse) override;
    bool SetLinearVelocity(Entity entity, const glm::vec3& velocity) override;
    bool SetAngularVelocity(Entity entity, const glm::vec3& velocity) override;
    std::optional<glm::vec3> LinearVelocity(Entity entity) const override;
    std::optional<glm::vec3> AngularVelocity(Entity entity) const override;
    glm::vec3 Gravity() const override;
    void SetGravity(const glm::vec3& gravity) override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace vt
