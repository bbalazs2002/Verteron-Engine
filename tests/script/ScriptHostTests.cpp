// ScriptHost through its C ABI table, the way a module calls it (runs natively, no WebAssembly needed).

#include <gtest/gtest.h>

#include <cstring>

#include "scene/SceneComponents.h"
#include "geometry/curves/GeometryLibrary.h"
#include "physics/PhysicsComponents.h"
#include "physics/PhysicsScene.h"
#include "script/ScriptHost.h"

namespace vt {
namespace {

struct Mover {
    float speed;
    i32 steps;
};

VtComponentDesc MoverDesc(const VtFieldDesc* fields, const Mover* defaults) {
    return VtComponentDesc{"test::Mover", 1, sizeof(Mover), alignof(Mover), 2, fields, defaults};
}

class ScriptHostTest : public ::testing::Test {
protected:
    ComponentRegistry registry;
    World world{registry};
    ScriptHost host{world};
    const VtModuleHost& api = host.Host();

    i32 RegisterMover() {
        static const VtFieldDesc fields[] = {
            {"speed", VT_FIELD_F32, 0, 4, VT_FIELD_RANGE, 0.0f, 10.0f, nullptr},
            {"steps", VT_FIELD_I32, 4, 4, 0, 0.0f, 0.0f, nullptr},
        };
        static const Mover defaults{2.5f, 0};
        const VtComponentDesc desc = MoverDesc(fields, &defaults);
        return api.componentRegister(api.context, &desc);
    }
};

TEST_F(ScriptHostTest, RegistersRuntimeComponentsWithOwnedNamesAndDefaults) {
    const i32 id = RegisterMover();
    ASSERT_GE(id, 0);
    EXPECT_EQ(api.componentFind(api.context, "test::Mover"), id);
    const ComponentInfo& info = registry.Info(static_cast<ComponentId>(id));
    EXPECT_TRUE(info.runtime);
    ASSERT_EQ(info.fields.size(), 2u);
    EXPECT_EQ(info.fields[0].name, "speed");
    EXPECT_TRUE(info.fields[0].attributes.hasRange);

    VtEntity e{};
    api.entityCreate(api.context, &e);
    api.componentAdd(api.context, &e, static_cast<u32>(id), nullptr); // default value
    const auto* mover = static_cast<const Mover*>(api.componentGet(api.context, &e, static_cast<u32>(id), 0));
    ASSERT_NE(mover, nullptr);
    EXPECT_FLOAT_EQ(mover->speed, 2.5f);

    // A duplicate name and an invalid layout are refused.
    EXPECT_EQ(RegisterMover(), -1);
    const VtFieldDesc outside[] = {{"x", VT_FIELD_VEC3, 4, 12, 0, 0, 0, nullptr}};
    const VtComponentDesc bad{"test::Bad", 1, 8, 4, 1, outside, nullptr};
    EXPECT_EQ(api.componentRegister(api.context, &bad), -1);
}

TEST_F(ScriptHostTest, QueriesHandOutColumnsAndClearRegistrationsTakesEverythingBack) {
    const i32 mover = RegisterMover();
    const ComponentId transformId = registry.Register<LocalTransform>();
    for (int i = 0; i < 3; ++i) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{});
        const Mover value{1.0f + static_cast<float>(i), 0};
        std::memcpy(world.AddRaw(e, static_cast<ComponentId>(mover)), &value, sizeof(value));
    }
    world.Add(world.Create(), LocalTransform{}); // no Mover: not matched

    const u32 ids[] = {transformId, static_cast<u32>(mover)};
    const u32 query = api.queryBegin(api.context, ids, 2, 0b10);
    ASSERT_NE(query, 0u);
    VtChunk chunk{};
    u32 seen = 0;
    while (api.queryNext(api.context, query, &chunk) != 0) {
        for (u32 row = 0; row < chunk.count; ++row) {
            static_cast<Mover*>(chunk.columns[1])[row].steps = 7;
            ++seen;
        }
    }
    api.queryEnd(api.context, query);
    EXPECT_EQ(seen, 3u);

    host.ClearRegistrations();
    EXPECT_FALSE(registry.IsRegistered(static_cast<ComponentId>(mover)));
    EXPECT_EQ(world.EntityCount(), 4u); // entities stay, only the module's component is gone
    EXPECT_EQ(world.Select<LocalTransform>().Count(), 4u);
}

TEST_F(ScriptHostTest, InputAndInvalidArgumentsAreSafe) {
    host.SetKeyDown(65, true);
    EXPECT_EQ(api.keyDown(api.context, 65), 1);
    EXPECT_EQ(api.keyDown(api.context, 66), 0);
    EXPECT_EQ(api.keyDown(api.context, 100000), 0);
    const VtEntity null{};
    EXPECT_EQ(api.entityAlive(api.context, &null), 0);
    EXPECT_EQ(api.componentGet(api.context, &null, 0, 1), nullptr);
    const u32 unknown[] = {999};
    EXPECT_EQ(api.queryBegin(api.context, unknown, 1, 0), 0u);
    EXPECT_EQ(api.systemRegister(api.context, "x", 99, nullptr, nullptr), -1);
}

TEST_F(ScriptHostTest, CurveQueriesAnswerFromTheLibrary) {
    // Without a library every query reports a missing curve.
    float point[3] = {9, 9, 9};
    EXPECT_EQ(api.curveFind(api.context, "line"), 0u);
    EXPECT_EQ(api.curveLength(api.context, 1), 0.0f);
    EXPECT_EQ(api.curveSample(api.context, 1, 0.0f, point, nullptr), 0);

    GeometryLibrary library;
    CurveData line;
    line.kind = CurveKind::Polyline;
    line.points = {{0, 0, 0, 1}, {10, 0, 0, 1}};
    const u32 id = library.AddCurve("line", line);
    host.SetGeometry(&library);
    EXPECT_EQ(api.curveFind(api.context, "line"), id);
    EXPECT_FLOAT_EQ(api.curveLength(api.context, id), 10.0f);
    float tangent[3] = {};
    ASSERT_EQ(api.curveSample(api.context, id, 2.5f, point, tangent), 1);
    EXPECT_NEAR(point[0], 2.5f, 1e-5f);
    EXPECT_NEAR(tangent[0], 1.0f, 1e-6f);
    ASSERT_EQ(api.curveSample(api.context, id, 50.0f, point, nullptr), 1); // clamped on an open curve
    EXPECT_NEAR(point[0], 10.0f, 1e-5f);
    const float probe[3] = {4.0f, 3.0f, 0.0f};
    float distance = 0.0f;
    ASSERT_EQ(api.curveClosest(api.context, id, probe, point, &distance), 1);
    EXPECT_NEAR(point[0], 4.0f, 1e-4f);
    EXPECT_NEAR(point[1], 0.0f, 1e-6f);
    EXPECT_NEAR(distance, 4.0f, 1e-4f);
    EXPECT_EQ(api.curveClosest(api.context, id + 1, probe, point, &distance), 0);
    host.SetGeometry(nullptr);
}

TEST_F(ScriptHostTest, InputActionsAndRawInput) {
    const VtInputBinding jumpKeys[] = {{VT_INPUT_KEY, 32, 1.0f}, {VT_INPUT_MOUSE_BUTTON, 0, 1.0f}};
    const VtInputActionDesc jump{"Jump", VT_INPUT_ACTION_BUTTON, "Jump up", jumpKeys, 2};
    const VtInputBinding moveKeys[] = {{VT_INPUT_KEY, 'D', 1.0f}, {VT_INPUT_KEY, 'A', -1.0f}, {VT_INPUT_MOUSE_AXIS, 0, 0.1f},
                                       {VT_INPUT_KEY, 999, 1.0f}}; // the last one is invalid: skipped
    const VtInputActionDesc move{"Move X", VT_INPUT_ACTION_AXIS, nullptr, moveKeys, 4};
    const u64 revision = host.InputActionsRevision();
    EXPECT_EQ(api.inputActionRegister(api.context, &jump), 0);
    EXPECT_EQ(api.inputActionRegister(api.context, &move), 1);
    EXPECT_EQ(api.inputActionRegister(api.context, &jump), -1); // the name is taken
    EXPECT_EQ(api.inputActionRegister(api.context, nullptr), -1);
    EXPECT_GT(host.InputActionsRevision(), revision);
    ASSERT_EQ(host.InputActions().size(), 2u);
    EXPECT_EQ(host.InputActions()[1].defaults.size(), 3u);

    host.SetKeyDown(32, true);
    EXPECT_EQ(api.inputAction(api.context, 0, VT_INPUT_PRESSED), 1.0f);
    EXPECT_EQ(api.inputAction(api.context, 0, VT_INPUT_DOWN), 1.0f);
    EXPECT_EQ(api.keyDown(api.context, 32), 1);
    host.EndInputFrame();
    EXPECT_EQ(api.inputAction(api.context, 0, VT_INPUT_PRESSED), 0.0f); // only in the frame it went down
    EXPECT_EQ(api.inputAction(api.context, 0, VT_INPUT_DOWN), 1.0f);
    host.SetKeyDown(32, false);
    EXPECT_EQ(api.inputAction(api.context, 0, VT_INPUT_RELEASED), 1.0f);

    host.SetKeyDown('A', true);
    host.Input().AddMouseDelta({5.0f, 2.0f});
    EXPECT_FLOAT_EQ(api.inputAction(api.context, 1, VT_INPUT_VALUE), -1.0f + 0.5f);
    EXPECT_FLOAT_EQ(api.inputQuery(api.context, VT_INPUT_MOUSE_AXIS, 1, VT_INPUT_VALUE), 2.0f);
    EXPECT_FLOAT_EQ(api.inputQuery(api.context, VT_INPUT_KEY, 'A', VT_INPUT_DOWN), 1.0f);
    EXPECT_EQ(api.inputAction(api.context, 7, VT_INPUT_DOWN), 0.0f); // no such action

    // The project's bindings replace the defaults.
    InputBindings bindings;
    bindings.actions["Move X"] = {InputBinding{InputSource::Key, 'L', 1.0f}};
    host.SetInputBindings(&bindings);
    EXPECT_FLOAT_EQ(api.inputAction(api.context, 1, VT_INPUT_VALUE), 0.0f);
    host.SetKeyDown('L', true);
    EXPECT_FLOAT_EQ(api.inputAction(api.context, 1, VT_INPUT_VALUE), 1.0f);
    host.SetInputBindings(nullptr);

    host.Input().SetMousePosition({10.0f, 20.0f}, true);
    host.SetPointerLocked(true);
    float mouse[4] = {};
    api.inputMouse(api.context, mouse);
    EXPECT_EQ(mouse[0], 10.0f);
    EXPECT_EQ(mouse[1], 20.0f);
    EXPECT_EQ(mouse[2], 1.0f);
    EXPECT_EQ(mouse[3], 1.0f);
    EXPECT_FALSE(host.TakePointerLockRequest().has_value());
    api.inputSetPointerLock(api.context, 1);
    EXPECT_EQ(host.TakePointerLockRequest(), std::optional<bool>(true));
    EXPECT_FALSE(host.TakePointerLockRequest().has_value()); // consumed

    // Without defaults, and an action defined in the project (its kind comes from there).
    const VtInputActionDesc bare{"Crouch", VT_INPUT_ACTION_BUTTON, nullptr, nullptr, 0};
    EXPECT_EQ(api.inputActionRegister(api.context, &bare), 2);
    const VtInputActionDesc project{"Lean", VT_INPUT_ACTION_PROJECT, nullptr, nullptr, 0};
    EXPECT_EQ(api.inputActionRegister(api.context, &project), 3);
    EXPECT_TRUE(host.InputActions()[3].fromProject);
    EXPECT_EQ(api.inputAction(api.context, 2, VT_INPUT_DOWN), 0.0f); // unbound
    InputBindings projectBindings;
    projectBindings.defined["Lean"] = ProjectInputAction{InputActionKind::Axis, ""};
    projectBindings.actions["Lean"] = {InputBinding{InputSource::Key, 'Q', -1.0f}};
    host.SetKeyDown('Q', true);
    host.SetInputBindings(&projectBindings);
    EXPECT_FLOAT_EQ(api.inputAction(api.context, 3, VT_INPUT_VALUE), -1.0f); // an axis: the scale counts
    host.SetInputBindings(nullptr);

    host.ClearRegistrations();
    EXPECT_TRUE(host.InputActions().empty());
}

TEST_F(ScriptHostTest, AnimationQueriesFindClips) {
    EXPECT_EQ(api.animationFind(api.context, "assets/animations/Door.vtanim"), 0u); // no library yet
    AnimationLibrary animations;
    AnimationClip clip;
    clip.duration = 2.5f;
    const u32 id = animations.Add("assets/animations/Door.vtanim", clip);
    host.SetAnimations(&animations);
    EXPECT_EQ(api.animationFind(api.context, "assets/animations/Door.vtanim"), id);
    EXPECT_EQ(api.animationFind(api.context, "assets/animations/Missing.vtanim"), 0u);
    EXPECT_EQ(api.animationFind(api.context, nullptr), 0u);
    EXPECT_FLOAT_EQ(api.animationDuration(api.context, id), 2.5f);
    EXPECT_FLOAT_EQ(api.animationDuration(api.context, id + 1), 0.0f);
    host.SetAnimations(nullptr);
}

TEST_F(ScriptHostTest, PhysicsCallsReachTheSimulation) {
    RegisterSceneComponents(registry);
    // Without a simulation every call answers "nothing".
    const VtEntity none{0, 0};
    const float down[3] = {0.0f, -1.0f, 0.0f};
    const float top[3] = {0.0f, 10.0f, 0.0f};
    VtRayHit hit{};
    EXPECT_EQ(api.physicsRaycast(api.context, top, down, 100.0f, &hit), 0);
    EXPECT_EQ(api.bodyApply(api.context, &none, VT_BODY_IMPULSE, down), 0);
    EXPECT_EQ(api.physicsContacts(api.context, 0, nullptr, 0), 0u);

    const Entity ground = world.Create();
    world.Add(ground, LocalTransform{glm::vec3(0, -0.5f, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    Collider slab;
    slab.size = glm::vec3(20.0f, 1.0f, 20.0f);
    world.Add(ground, slab);
    const Entity ball = world.Create();
    world.Add(ball, LocalTransform{glm::vec3(0, 3, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    Collider sphere;
    sphere.shape = static_cast<u32>(ColliderShape::Sphere);
    world.Add(ball, sphere);
    world.Add(ball, RigidBody{});
    PhysicsScene physics;
    physics.Sync(world);
    host.SetPhysics(&physics);

    ASSERT_EQ(api.physicsRaycast(api.context, top, down, 100.0f, &hit), 1);
    EXPECT_EQ(hit.entity.index, ball.index);
    EXPECT_NEAR(hit.point[1], 3.5f, 1e-3f);

    const VtEntity b{ball.index, ball.generation};
    const float impulse[3] = {3.0f, 0.0f, 0.0f};
    EXPECT_EQ(api.bodyApply(api.context, &b, VT_BODY_IMPULSE, impulse), 1);
    float linear[3] = {};
    EXPECT_EQ(api.bodyVelocity(api.context, &b, linear, nullptr), 1);
    EXPECT_NEAR(linear[0], 3.0f, 1e-3f);
    const VtEntity g{ground.index, ground.generation};
    EXPECT_EQ(api.bodyApply(api.context, &g, VT_BODY_IMPULSE, impulse), 0); // static

    const float zero[3] = {0.0f, 0.0f, 0.0f};
    EXPECT_EQ(api.bodyApply(api.context, &b, VT_BODY_LINEAR_VELOCITY, zero), 1);
    u32 contacts = 0;
    for (int i = 0; i < 180 && contacts == 0; ++i) {
        physics.Update(world, 1.0f / 60.0f);
        contacts = api.physicsContacts(api.context, 0, nullptr, 0);
    }
    ASSERT_GT(contacts, 0u);
    VtContact contact{};
    EXPECT_EQ(api.physicsContacts(api.context, 0, &contact, 1), contacts);
    EXPECT_EQ(contact.kind, 0u);
    EXPECT_EQ(api.physicsContacts(api.context, contacts, &contact, 1), contacts); // past the end: nothing copied

    float gravity[3] = {};
    const float moon[3] = {0.0f, -1.62f, 0.0f};
    api.physicsGravity(api.context, moon, gravity);
    EXPECT_FLOAT_EQ(gravity[1], -1.62f);
    host.SetPhysics(nullptr);
}

} // namespace
} // namespace vt
