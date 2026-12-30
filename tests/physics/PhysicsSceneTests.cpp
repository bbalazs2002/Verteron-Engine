#include <gtest/gtest.h>

#include <glm/gtc/quaternion.hpp>

#include "ecs/World.h"
#include "physics/PhysicsComponents.h"
#include "physics/PhysicsScene.h"
#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

class PhysicsSceneTest : public ::testing::Test {
protected:
    PhysicsSceneTest() : world(registry) { RegisterSceneComponents(registry); }

    // A static box whose top face is at y = 0.
    Entity Ground() {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{glm::vec3(0, -0.5f, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
        Collider collider;
        collider.size = glm::vec3(40.0f, 1.0f, 40.0f);
        world.Add(e, collider);
        return e;
    }

    Entity Ball(const glm::vec3& at, f32 radius = 0.5f) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{at, glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
        Collider collider;
        collider.shape = static_cast<u32>(ColliderShape::Sphere);
        collider.radius = radius;
        world.Add(e, collider);
        world.Add(e, RigidBody{});
        return e;
    }

    void Run(PhysicsScene& physics, f32 seconds) {
        for (f32 t = 0.0f; t < seconds; t += 1.0f / 60.0f) {
            physics.Update(world, 1.0f / 60.0f);
        }
    }

    ComponentRegistry registry;
    World world;
};

TEST_F(PhysicsSceneTest, ABallFallsAndRestsOnTheGround) {
    Ground();
    const Entity ball = Ball(glm::vec3(0, 5, 0));
    PhysicsScene physics;
    physics.Update(world, 0.5f);
    EXPECT_LT(world.GetConst<LocalTransform>(ball)->position.y, 5.0f); // falling
    Run(physics, 4.0f);
    EXPECT_NEAR(world.GetConst<LocalTransform>(ball)->position.y, 0.5f, 0.03f);
    EXPECT_EQ(physics.Stats().bodies, 2u);
}

TEST_F(PhysicsSceneTest, AChildBodyWritesItsLocalTransform) {
    Ground();
    const Entity parent = world.Create();
    world.Add(parent, LocalTransform{glm::vec3(10, 0, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    const Entity ball = Ball(glm::vec3(0, 3, 0));
    world.Add(ball, Parent{parent});
    PhysicsScene physics;
    Run(physics, 4.0f);
    const LocalTransform& local = *world.GetConst<LocalTransform>(ball);
    EXPECT_NEAR(local.position.x, 0.0f, 0.05f); // stays local to the parent
    EXPECT_NEAR(local.position.y, 0.5f, 0.03f);
    EXPECT_NEAR(glm::vec3(WorldMatrix(world, ball)[3]).x, 10.0f, 0.05f);
}

TEST_F(PhysicsSceneTest, RaycastsHitBodiesButNotTriggers) {
    const Entity ground = Ground();
    const Entity trigger = world.Create();
    world.Add(trigger, LocalTransform{glm::vec3(0, 2, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    Collider volume;
    volume.trigger = true;
    world.Add(trigger, volume);
    PhysicsScene physics;
    physics.Sync(world);
    const std::optional<RayHit> hit = physics.Raycast(glm::vec3(0, 10, 0), glm::vec3(0, -2, 0), 100.0f);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->entity, ground);
    EXPECT_NEAR(hit->distance, 10.0f, 1e-3f);
    EXPECT_NEAR(hit->normal.y, 1.0f, 1e-3f);
    EXPECT_FALSE(physics.Raycast(glm::vec3(0, 10, 0), glm::vec3(0, 1, 0), 100.0f));
    EXPECT_FALSE(physics.Raycast(glm::vec3(0, 10, 0), glm::vec3(0, -1, 0), 5.0f));
}

TEST_F(PhysicsSceneTest, ContactsBeginAndTriggersDoNotStopBodies) {
    const Entity ground = Ground();
    const Entity trigger = world.Create();
    world.Add(trigger, LocalTransform{glm::vec3(0, 2, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    Collider volume;
    volume.trigger = true;
    world.Add(trigger, volume);
    const Entity ball = Ball(glm::vec3(0, 4, 0));
    PhysicsScene physics;
    bool touchedTrigger = false;
    bool touchedGround = false;
    for (int i = 0; i < 240; ++i) {
        physics.Update(world, 1.0f / 60.0f);
        for (const ContactEvent& c : physics.Contacts()) {
            const bool involvesBall = c.a == ball || c.b == ball;
            if (c.kind == ContactEventKind::Begin && involvesBall && (c.a == trigger || c.b == trigger)) {
                touchedTrigger = true;
            }
            if (c.kind == ContactEventKind::Begin && involvesBall && (c.a == ground || c.b == ground)) {
                touchedGround = true;
            }
        }
    }
    EXPECT_TRUE(touchedTrigger);
    EXPECT_TRUE(touchedGround);
    EXPECT_NEAR(world.GetConst<LocalTransform>(ball)->position.y, 0.5f, 0.03f); // passed through the trigger
}

TEST_F(PhysicsSceneTest, MovingTheNodeTeleportsAndRemovingTheColliderDropsTheBody) {
    Ground();
    const Entity ball = Ball(glm::vec3(0, 0.5f, 0));
    PhysicsScene physics;
    Run(physics, 0.5f);
    world.Get<LocalTransform>(ball)->position = glm::vec3(5, 0.5f, 0); // a gizmo or game code moved it
    Run(physics, 0.5f);
    EXPECT_NEAR(world.GetConst<LocalTransform>(ball)->position.x, 5.0f, 0.05f);

    // A settings change rebuilds the body: a larger ball rests higher.
    world.Get<Collider>(ball)->radius = 1.0f;
    Run(physics, 2.0f);
    EXPECT_NEAR(world.GetConst<LocalTransform>(ball)->position.y, 1.0f, 0.03f);

    world.Remove<Collider>(ball);
    physics.Update(world, 1.0f / 60.0f);
    EXPECT_EQ(physics.Stats().bodies, 1u);
    world.Destroy(ball);
    physics.Update(world, 1.0f / 60.0f);
    EXPECT_EQ(physics.Stats().bodies, 1u);
}

TEST_F(PhysicsSceneTest, ImpulsesAndVelocitiesActOnDynamicBodiesOnly) {
    const Entity ground = Ground();
    const Entity ball = Ball(glm::vec3(0, 0.5f, 0));
    PhysicsScene physics;
    physics.SetGravity(glm::vec3(0.0f));
    EXPECT_EQ(physics.Gravity(), glm::vec3(0.0f));
    physics.Sync(world);
    EXPECT_FALSE(physics.AddImpulse(ground, glm::vec3(1, 0, 0)));
    EXPECT_FALSE(physics.AddForce(world.Create(), glm::vec3(1, 0, 0)));
    ASSERT_TRUE(physics.AddImpulse(ball, glm::vec3(2, 0, 0))); // 1 kg: 2 m/s
    EXPECT_NEAR(physics.LinearVelocity(ball)->x, 2.0f, 1e-3f);
    Run(physics, 1.0f);
    EXPECT_GT(world.GetConst<LocalTransform>(ball)->position.x, 1.5f);
    ASSERT_TRUE(physics.SetLinearVelocity(ball, glm::vec3(0.0f)));
    EXPECT_NEAR(glm::length(*physics.LinearVelocity(ball)), 0.0f, 1e-6f);
    EXPECT_TRUE(physics.LinearVelocity(ground).has_value());
}

TEST_F(PhysicsSceneTest, AKinematicBodyFollowsItsNodeAndPushes) {
    Ground();
    const Entity pusher = world.Create();
    world.Add(pusher, LocalTransform{glm::vec3(-3, 0.5f, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    world.Add(pusher, Collider{});
    RigidBody kinematic;
    kinematic.motion = static_cast<u32>(BodyMotion::Kinematic);
    world.Add(pusher, kinematic);
    const Entity ball = Ball(glm::vec3(0, 0.5f, 0));
    PhysicsScene physics;
    for (int i = 0; i < 120; ++i) {
        world.Get<LocalTransform>(pusher)->position.x += 0.05f; // 3 m/s
        physics.Update(world, 1.0f / 60.0f);
    }
    EXPECT_NEAR(world.GetConst<LocalTransform>(pusher)->position.x, 3.0f, 1e-4f); // never moved by physics
    EXPECT_GT(world.GetConst<LocalTransform>(ball)->position.x, 3.5f);            // pushed ahead of it
}

TEST_F(PhysicsSceneTest, SceneGravityAndGlobalForcesPushDynamicBodies) {
    const Entity light = Ball(glm::vec3(0, 0, 0));
    const Entity heavy = Ball(glm::vec3(0, 0, 10));
    world.Get<RigidBody>(heavy)->mass = 4.0f;
    world.Get<RigidBody>(light)->linearDamping = 0.0f;
    world.Get<RigidBody>(heavy)->linearDamping = 0.0f;
    PhysicsScene physics;
    ScenePhysics settings;
    settings.gravityDirection = {0.0f, 0.0f, 0.0f}; // no gravity
    GlobalForce wind;
    wind.direction = {2.0f, 0.0f, 0.0f}; // normalized when applied
    wind.strength = 1.0f;                // 1 m/s² for every body
    settings.forces.push_back(wind);
    physics.SetScenePhysics(settings);
    EXPECT_EQ(physics.Gravity(), glm::vec3(0.0f));
    Run(physics, 1.0f);
    // x = a t² / 2 = 0.5 m for both (acceleration mode), and nothing falls.
    EXPECT_NEAR(world.GetConst<LocalTransform>(light)->position.x, 0.5f, 0.05f);
    EXPECT_NEAR(world.GetConst<LocalTransform>(heavy)->position.x, 0.5f, 0.05f);
    EXPECT_NEAR(world.GetConst<LocalTransform>(light)->position.y, 0.0f, 1e-3f);

    // Force mode: 4 N moves the 1 kg ball four times as far as the 4 kg one.
    settings.forces[0].mode = GlobalForceMode::Force;
    settings.forces[0].strength = 4.0f;
    settings.forces.push_back(GlobalForce{});
    settings.forces[1].enabled = false; // switched off: no effect
    physics.SetScenePhysics(settings);
    physics.SetLinearVelocity(light, glm::vec3(0.0f));
    physics.SetLinearVelocity(heavy, glm::vec3(0.0f));
    const f32 lightStart = world.GetConst<LocalTransform>(light)->position.x;
    const f32 heavyStart = world.GetConst<LocalTransform>(heavy)->position.x;
    Run(physics, 1.0f);
    const f32 lightMoved = world.GetConst<LocalTransform>(light)->position.x - lightStart;
    const f32 heavyMoved = world.GetConst<LocalTransform>(heavy)->position.x - heavyStart;
    EXPECT_NEAR(lightMoved, 2.0f, 0.15f);
    EXPECT_NEAR(heavyMoved, 0.5f, 0.05f);

    // Gravity sideways.
    settings.forces.clear();
    settings.gravityDirection = {0.0f, 0.0f, -1.0f};
    settings.gravityStrength = 3.0f;
    physics.SetScenePhysics(settings);
    EXPECT_EQ(physics.Gravity(), glm::vec3(0.0f, 0.0f, -3.0f));
}

TEST(ScenePhysics, RoundTripsAndToleratesOldOrBadFiles) {
    ScenePhysics physics;
    physics.gravityDirection = {0.0f, 0.0f, -1.0f};
    physics.gravityStrength = 3.5f;
    GlobalForce wind;
    wind.name = "Breeze";
    wind.mode = GlobalForceMode::Force;
    wind.direction = {0.0f, 0.0f, 1.0f};
    wind.strength = 12.0f;
    wind.enabled = false;
    physics.forces.push_back(wind);
    const JsonValue json = SaveScenePhysics(physics);
    EXPECT_EQ(LoadScenePhysics(&json), physics);
    EXPECT_EQ(LoadScenePhysics(nullptr), ScenePhysics{}); // a scene from before the settings

    JsonValue bad;
    std::string error;
    ASSERT_TRUE(ParseJson(R"({"gravity": {"direction": [0, 1], "strength": "x"},
                              "forces": [7, {"name": "Odd", "mode": "magic"}]})", bad, error)) << error;
    std::vector<std::string> warnings;
    const ScenePhysics loaded = LoadScenePhysics(&bad, &warnings);
    EXPECT_EQ(loaded.Gravity(), glm::vec3(0.0f, -9.81f, 0.0f)); // the defaults stay
    ASSERT_EQ(loaded.forces.size(), 1u);
    EXPECT_EQ(loaded.forces[0].name, "Odd");
    EXPECT_EQ(loaded.forces[0].mode, GlobalForceMode::Acceleration);
    EXPECT_EQ(warnings.size(), 4u);
}

TEST(PhysicsScene, ScenesComeAndGo) {
    for (int i = 0; i < 3; ++i) {
        PhysicsScene a;
        PhysicsScene b;
        EXPECT_EQ(a.Stats().bodies, 0u);
    }
}

} // namespace
} // namespace vt
