// ScriptHost through its C ABI table, the way a module calls it (runs natively, no WebAssembly needed).

#include <gtest/gtest.h>

#include <cstring>

#include "scene/SceneComponents.h"
#include "geometry/curves/GeometryLibrary.h"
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

} // namespace
} // namespace vt
