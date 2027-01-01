// GameCode with real game modules built by the SDK (WebAssembly only): load, run, hot reload with state
// transfer, a trapping system, and a failed reload that keeps the previous module.

#include <gtest/gtest.h>

#include <cstring>
#include <span>
#include <string>

#include "core/serialization/Json.h"
#include "physics/PhysicsScene.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"
#include "ui/UiComponents.h"
#include "script/GameCode.h"
#include "geometry/curves/GeometryLibrary.h"
#include <cmath>
#include <glm/gtc/quaternion.hpp>

#if VT_TEST_MODULE_FIXTURES
extern const unsigned char k_game_v1_wasm[];
extern const std::size_t k_game_v1_wasm_size;
extern const unsigned char k_game_v2_wasm[];
extern const std::size_t k_game_v2_wasm_size;
extern const unsigned char k_game_trap_wasm[];
extern const std::size_t k_game_trap_wasm_size;
extern const unsigned char k_game_fail_wasm[];
extern const std::size_t k_game_fail_wasm_size;
extern const unsigned char k_game_parallel_wasm[];
extern const std::size_t k_game_parallel_wasm_size;
extern const unsigned char k_game_parallel_misuse_wasm[];
extern const std::size_t k_game_parallel_misuse_wasm_size;
extern const unsigned char k_game_template_wasm[];
extern const std::size_t k_game_template_wasm_size;
extern const unsigned char k_game_flow_wasm[];
extern const std::size_t k_game_flow_wasm_size;
extern const unsigned char k_game_spire_wasm[];
extern const std::size_t k_game_spire_wasm_size;
extern const unsigned char k_spire_scene[];
extern const std::size_t k_spire_scene_size;
#endif

namespace vt {
namespace {

#if VT_TEST_MODULE_FIXTURES

std::span<const u8> Bytes(const unsigned char* data, std::size_t size) {
    return {data, size};
}

struct MoverView {
    const ComponentInfo* info;
    const u8* data;
    template <typename T>
    T Field(std::string_view name) const {
        for (const FieldInfo& f : info->fields) {
            if (f.name == name) {
                T value{};
                std::memcpy(&value, data + f.offset, sizeof(T));
                return value;
            }
        }
        ADD_FAILURE() << "no field " << name;
        return T{};
    }
    std::string Text(std::string_view name) const {
        for (const FieldInfo& f : info->fields) {
            if (f.name == name) {
                return std::string(reinterpret_cast<const char*>(data + f.offset));
            }
        }
        return {};
    }
};

class GameCodeTest : public ::testing::Test {
protected:
    ComponentRegistry registry;
    World world{registry};
    ModuleLoader loader;
    GameCode game{world, loader};

    Entity OnlyMover(MoverView& view) {
        const auto id = registry.FindByName("Mover");
        EXPECT_TRUE(id.has_value());
        Entity found;
        world.ForEachEntity([&](Entity e) {
            if (id && world.HasRaw(e, *id)) {
                found = e;
            }
        });
        if (found) {
            view = MoverView{&registry.Info(*id), static_cast<const u8*>(world.GetRaw(found, *id, false))};
        }
        return found;
    }
};

TEST_F(GameCodeTest, RunsSystemsAndHotReloadKeepsState) {
    std::string error;
    ASSERT_TRUE(game.Load(Bytes(k_game_v1_wasm, k_game_v1_wasm_size), "game", error)) << error;
    EXPECT_EQ(game.Host().Systems().size(), 2u);
    game.BeginPlay();
    ASSERT_TRUE(game.Update(0.05f, error)) << error; // Start spawns, Update moves
    ASSERT_TRUE(game.Update(0.05f, error)) << error;
    MoverView view{};
    const Entity e = OnlyMover(view);
    ASSERT_TRUE(e);
    EXPECT_EQ(view.Field<i32>("steps"), 2);
    EXPECT_EQ(view.Text("label"), "spawned");
    EXPECT_NEAR(world.Get<LocalTransform>(e)->position.x, 2.0f * 0.05f, 1e-5f); // first Update has dt 0

    std::vector<std::string> warnings;
    ASSERT_TRUE(game.Load(Bytes(k_game_v2_wasm, k_game_v2_wasm_size), "game", error, &warnings)) << error;
    const Entity same = OnlyMover(view);
    EXPECT_EQ(same, e);
    EXPECT_EQ(view.Field<i32>("steps"), 2);           // kept by name
    EXPECT_FLOAT_EQ(view.Field<f32>("bonus"), 5.0f);  // new field: default
    EXPECT_EQ(view.Text("label"), "spawned");         // String<16> -> String<32>
    ASSERT_TRUE(game.Update(0.1f, error)) << error;
    OnlyMover(view);
    EXPECT_EQ(view.Field<i32>("steps"), 12);
    EXPECT_NEAR(world.Get<LocalTransform>(e)->position.y, 0.7f, 1e-5f);

    game.Unload();
    EXPECT_FALSE(registry.FindByName("Mover").has_value());
    EXPECT_TRUE(world.IsAlive(e)); // the entity stays, without the module's component
    EXPECT_EQ(loader.LoadedCount(), 0u);
}

TEST_F(GameCodeTest, GameFlowCallsCloneScaleTimeAndAskForAReset) {
    RegisterSceneComponents(registry);
    AssetCatalog catalog;
    catalog.SetMeshName(6, "Cube");
    game.Host().SetCatalog(&catalog);
    std::string error;
    ASSERT_TRUE(game.Load(Bytes(k_game_flow_wasm, k_game_flow_wasm_size), "game", error)) << error;
    const auto templateId = registry.FindByName("Template");
    const auto probeId = registry.FindByName("FlowProbe");
    ASSERT_TRUE(templateId && probeId);
    const Entity holder = world.Create();
    world.Add(holder, LocalTransform{});
    const Entity prefab = world.Create();
    world.Add(prefab, LocalTransform{glm::vec3(4, 0, 0)});
    world.Add(prefab, Parent{holder});
    world.AddRaw(prefab, *templateId);
    const Entity part = world.Create();
    world.Add(part, LocalTransform{});
    world.Add(part, Parent{prefab});
    const usize before = world.EntityCount();

    game.BeginPlay();
    ASSERT_TRUE(game.Update(0.1f, error)) << error; // Start makes the probe; Flow copies the prefab
    EXPECT_EQ(world.EntityCount(), before + 1 + 2);   // the probe, the copy and its child
    EXPECT_FLOAT_EQ(game.Host().TimeScale(), 0.5f);
    usize hidden = 0;
    world.Select<const Visibility, const Parent>().Each([&](const Visibility& v, const Parent& p) {
        hidden += v.hiddenInGame && p.entity == holder ? 1 : 0; // the copy, next to the prefab
    });
    EXPECT_EQ(hidden, 1u);

    ASSERT_TRUE(game.Update(0.1f, error)) << error;
    Entity probe;
    world.ForEachEntity([&](Entity e) {
        if (world.HasRaw(e, *probeId)) {
            probe = e;
        }
    });
    ASSERT_TRUE(probe);
    float values[2];
    i32 mesh = 0;
    std::memcpy(values, world.GetRaw(probe, *probeId, false), sizeof(values));
    std::memcpy(&mesh, static_cast<const u8*>(world.GetRaw(probe, *probeId, false)) + 8, sizeof(mesh));
    EXPECT_FLOAT_EQ(values[0], 0.05f); // scaled
    EXPECT_FLOAT_EQ(values[1], 0.1f);  // unscaled
    EXPECT_EQ(mesh, 6);
    EXPECT_FALSE(game.Host().TakeSceneResetRequest());
    ASSERT_TRUE(game.Update(0.1f, error)) << error; // third frame: ResetScene
    EXPECT_TRUE(game.Host().TakeSceneResetRequest());
    game.BeginPlay(false); // what the application does after restoring the scene
    EXPECT_FLOAT_EQ(game.Host().TimeScale(), 1.0f);
    game.Host().SetCatalog(nullptr);
}

// The Spire sample game (demos/spire) with its scene: the menu, Play, walking, and Restart (a scene reset).
TEST_F(GameCodeTest, SpireRunsFromTheMenuToARestart) {
    RegisterSceneComponents(registry);
    std::string error;
    ASSERT_TRUE(game.Load(Bytes(k_game_spire_wasm, k_game_spire_wasm_size), "game", error)) << error;
    JsonValue json;
    ASSERT_TRUE(ParseJson(std::string_view(reinterpret_cast<const char*>(k_spire_scene), k_spire_scene_size), json, error))
        << error;
    AssetCatalog catalog; // no meshes or materials here: renderers load without them (warnings only)
    const SceneLoadResult loaded = LoadScene(world, json, catalog);
    ASSERT_TRUE(loaded.ok) << loaded.error;
    EXPECT_TRUE(loaded.unknown.empty()) << loaded.unknown.front().type; // every game type is registered
    InputMap map;
    std::vector<std::string> warnings;
    ASSERT_TRUE(ParseJson(R"({"format": "verteron.input", "version": 1, "actions": {
        "Move X": {"kind": "axis", "bindings": [{"input": "D"}, {"input": "A", "scale": -1}]},
        "Move Z": {"kind": "axis", "bindings": [{"input": "W"}, {"input": "S", "scale": -1}]},
        "Jump": {"kind": "button", "bindings": [{"input": "Space"}]},
        "Sprint": {"kind": "button", "bindings": [{"input": "Shift"}]},
        "Fire": {"kind": "button", "bindings": [{"input": "Mouse Left"}]},
        "Menu": {"kind": "button", "bindings": [{"input": "P"}, {"input": "Escape"}]},
        "Resume": {"kind": "button", "bindings": [{"input": "P"}]}}})",
                          json, error));
    ASSERT_TRUE(LoadInputMap(json, map, error, &warnings)) << error;
    game.Host().SetInputMap(&map);
    PhysicsScene physics;
    physics.Sync(world);
    game.Host().SetPhysics(&physics);

    const ComponentId gameId = *registry.FindByName("spire::Game");
    const ComponentId playerId = *registry.FindByName("spire::Player");
    const ComponentId buttonId = *registry.FindByName("spire::MenuButton");
    auto entityWith = [&](ComponentId id) {
        Entity found;
        world.ForEachEntity([&](Entity e) {
            if (!found && world.HasRaw(e, id)) {
                found = e;
            }
        });
        return found;
    };
    auto phase = [&] {
        i32 value = -1;
        std::memcpy(&value, world.GetRaw(entityWith(gameId), gameId, false), sizeof(value)); // Game::phase is first
        return value;
    };
    auto click = [&](i32 action) { // what the engine's UI does for one frame
        world.ForEachEntity([&](Entity e) {
            i32 a = -1;
            if (world.HasRaw(e, buttonId)) {
                std::memcpy(&a, world.GetRaw(e, buttonId, false), sizeof(a));
                world.Get<UiButton>(e)->clicked = a == action;
            }
        });
    };
    auto step = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            ASSERT_TRUE(game.Update(1.0f / 60.0f, error)) << error;
            physics.Update(world, 1.0f / 60.0f * game.Host().TimeScale());
            game.Host().EndInputFrame();
            click(-1);
            if (const std::optional<bool> lock = game.Host().TakePointerLockRequest()) {
                game.Host().SetPointerLocked(*lock); // what the browser does
            }
        }
    };
    auto count = [&](ComponentId id) {
        int n = 0;
        world.ForEachEntity([&](Entity e) { n += world.HasRaw(e, id) ? 1 : 0; });
        return n;
    };
    auto press = [&](u32 key) { // one key press, over two frames
        game.Host().SetKeyDown(key, true);
        step(1);
        game.Host().SetKeyDown(key, false);
        step(1);
    };

    game.BeginPlay();
    step(3);
    EXPECT_EQ(phase(), 0); // the main menu
    const Entity player = entityWith(playerId);
    const f32 startZ = world.GetConst<LocalTransform>(player)->position.z;
    click(0); // Play
    step(1);
    EXPECT_EQ(phase(), 1);
    // Walking into the pillar (radius 2.5): the player stops at it (the body has a rotation lock).
    game.Host().SetKeyDown(87, true); // W: forward is -Z at the start
    step(45);
    EXPECT_LT(world.GetConst<LocalTransform>(player)->position.z, startZ - 1.0f);
    step(180);
    game.Host().SetKeyDown(87, false);
    const glm::vec3 at = world.GetConst<LocalTransform>(player)->position;
    EXPECT_GT(glm::length(glm::vec2(at.x, at.z)), 2.5f + 0.35f) << at.x << " " << at.y << " " << at.z; // not inside
    EXPECT_NEAR(at.y, 0.9f, 0.1f); // standing on the ground, not sunk into it

    // A shot from 5.5 m before the pillar: a muzzle flash and a tracer appear (cloned templates with a Transient).
    world.Get<LocalTransform>(player)->position = glm::vec3(0.0f, 0.9f, 8.0f);
    step(2);
    const ComponentId transientId = *registry.FindByName("spire::Transient");
    EXPECT_EQ(count(transientId), 0);
    game.Host().Input().SetMouseButton(InputMouseButton::Left, true);
    step(1);
    game.Host().Input().SetMouseButton(InputMouseButton::Left, false);
    step(1);
    EXPECT_EQ(count(transientId), 2);
    step(30);
    EXPECT_EQ(count(transientId), 0); // both gone again

    // Escape pauses and never resumes (the browser may pass it on after releasing the pointer); P resumes.
    press(27);
    EXPECT_EQ(phase(), 2);
    press(27);
    EXPECT_EQ(phase(), 2);
    step(30);
    press(27);
    EXPECT_EQ(phase(), 2);
    press(80);
    EXPECT_EQ(phase(), 1);
    // The browser releasing the pointer (its own Escape) pauses too; the Resume button resumes.
    step(2);
    game.Host().SetPointerLocked(false);
    step(2);
    EXPECT_EQ(phase(), 2);
    click(2); // Resume
    step(2);
    EXPECT_EQ(phase(), 1);

    // The beacon's trigger at the top finishes the run and shows the finish page.
    world.Get<LocalTransform>(player)->position = glm::vec3(0.0f, 45.6f, 0.0f);
    step(10);
    EXPECT_EQ(phase(), 3);
    const ComponentId pageId = *registry.FindByName("spire::MenuPage");
    bool finishShown = false;
    world.ForEachEntity([&](Entity e) {
        i32 page = -1;
        if (world.HasRaw(e, pageId)) {
            std::memcpy(&page, world.GetRaw(e, pageId, false), sizeof(page));
            const Visibility* visibility = world.GetConst<Visibility>(e);
            finishShown = finishShown || (page == 4 && visibility != nullptr && !visibility->hiddenInGame);
        }
    });
    EXPECT_TRUE(finishShown);
    EXPECT_FALSE(game.Host().TakeSceneResetRequest());
    click(3); // Restart (on the finish page)
    step(1);
    EXPECT_TRUE(game.Host().TakeSceneResetRequest());
    game.Host().SetPhysics(nullptr);
}

TEST_F(GameCodeTest, InputActionsComeFromTheProjectInputMap) {
    InputMap map; // "Jump" is not defined yet
    game.Host().SetInputMap(&map);
    std::string error;
    ASSERT_TRUE(game.Load(Bytes(k_game_v1_wasm, k_game_v1_wasm_size), "game", error)) << error;
    ASSERT_EQ(game.Host().InputActions().size(), 1u);
    EXPECT_EQ(game.Host().InputActions()[0], "Jump");
    game.BeginPlay();
    game.Host().SetKeyDown(32, true);
    ASSERT_TRUE(game.Update(0.05f, error)) << error; // Start spawns (and the first Update moves)
    MoverView view{};
    OnlyMover(view);
    EXPECT_EQ(view.Field<i32>("steps"), 1); // not in the map: never fires
    map.actions["Jump"] = InputAction{InputActionKind::Button, "Jump up", {InputBinding{InputSource::Key, 32, 1.0f}}};
    ASSERT_TRUE(game.Update(0.05f, error)) << error;
    OnlyMover(view);
    EXPECT_EQ(view.Field<i32>("steps"), 101);
    map.actions["Jump"].bindings = {InputBinding{InputSource::Key, 'J', 1.0f}}; // rebound to J
    ASSERT_TRUE(game.Update(0.05f, error)) << error;
    OnlyMover(view);
    EXPECT_EQ(view.Field<i32>("steps"), 102);
    game.Host().SetKeyDown('J', true);
    ASSERT_TRUE(game.Update(0.05f, error)) << error;
    OnlyMover(view);
    EXPECT_EQ(view.Field<i32>("steps"), 202);
    ASSERT_TRUE(game.Load(Bytes(k_game_v2_wasm, k_game_v2_wasm_size), "game", error)) << error;
    EXPECT_TRUE(game.Host().InputActions().empty()); // version 2 asks for none
    game.Host().SetInputMap(nullptr);
}

TEST_F(GameCodeTest, TrapStopsTheSystemsAndAFailedReloadKeepsThePreviousModule) {
    std::string error;
    ASSERT_TRUE(game.Load(Bytes(k_game_trap_wasm, k_game_trap_wasm_size), "trap", error)) << error;
    game.BeginPlay();
    EXPECT_FALSE(game.Update(0.016f, error));
    EXPECT_NE(error.find("system 'Trap'"), std::string::npos) << error;
    EXPECT_TRUE(game.Failed());
    EXPECT_TRUE(game.Update(0.016f, error)); // stopped: nothing runs until the next BeginPlay or Load

    ASSERT_TRUE(game.Load(Bytes(k_game_v1_wasm, k_game_v1_wasm_size), "game", error)) << error;
    game.BeginPlay();
    ASSERT_TRUE(game.Update(0.05f, error)) << error;
    MoverView view{};
    const Entity e = OnlyMover(view);
    ASSERT_TRUE(e);

    error.clear();
    EXPECT_FALSE(game.Load(Bytes(k_game_fail_wasm, k_game_fail_wasm_size), "broken", error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(game.ModuleName(), "game"); // the previous module is back, with its state
    EXPECT_EQ(OnlyMover(view), e);
    EXPECT_EQ(view.Text("label"), "spawned");
    EXPECT_EQ(loader.LoadedCount(), 1u);
}

TEST_F(GameCodeTest, BackgroundLoadSwapsInWhenReady) {
    std::string error;
    // In the browser WebAssembly.compile finishes on the event loop, which never runs inside a test body:
    // a background compilation stays pending, and unloading cancels it.
    ASSERT_TRUE(game.BeginLoad(Bytes(k_game_v1_wasm, k_game_v1_wasm_size), "game", error)) << error;
    EXPECT_TRUE(game.Loading());
    EXPECT_EQ(game.PollLoad(error), GameCode::LoadProgress::Compiling);
    game.Unload();
    EXPECT_FALSE(game.Loading());
    EXPECT_EQ(loader.LoadedCount(), 0u);

    loader.SetSynchronousCompile(true);
    ASSERT_TRUE(game.BeginLoad(Bytes(k_game_trap_wasm, k_game_trap_wasm_size), "first", error)) << error;
    ASSERT_TRUE(game.BeginLoad(Bytes(k_game_v1_wasm, k_game_v1_wasm_size), "game", error)) << error; // replaces it
    EXPECT_FALSE(game.Loaded());
    ASSERT_EQ(game.PollLoad(error), GameCode::LoadProgress::Ready) << error;
    EXPECT_FALSE(game.Loaded()); // not swapped in before FinishLoad
    ASSERT_TRUE(game.FinishLoad(error)) << error;
    EXPECT_TRUE(game.Loaded());
    EXPECT_EQ(game.ModuleName(), "game");
    EXPECT_EQ(loader.LoadedCount(), 1u);
    EXPECT_EQ(game.PollLoad(error), GameCode::LoadProgress::Idle);

    const u8 garbage[] = {0, 'a', 's', 'm', 1, 0, 0, 0, 0xff};
    EXPECT_FALSE(game.BeginLoad(garbage, "garbage", error));
    EXPECT_EQ(game.ModuleName(), "game");
}

// The module on the job system's workers (ModuleLoader + ScriptHost with the same JobSystem).
class ParallelGameCodeTest : public ::testing::Test {
protected:
    ComponentRegistry registry;
    World world{registry};
    JobSystem jobs{3};
    ModuleLoader loader{HeapFor(MemoryTag::Tests), &jobs};
    GameCode game{world, loader, &jobs};

    void ExpectParticles(i32 updates) {
        const auto id = registry.FindByName("Particle");
        ASSERT_TRUE(id.has_value());
        const ComponentInfo& info = registry.Info(*id);
        u32 count = 0;
        u32 wrong = 0;
        world.ForEachEntity([&](Entity e) {
            if (!world.HasRaw(e, *id)) {
                return;
            }
            ++count;
            i32 value = 0;
            std::memcpy(&value, static_cast<const u8*>(world.GetRaw(e, *id, false)) + info.fields[1].offset, sizeof(value));
            wrong += value == updates ? 0 : 1;
        });
        EXPECT_EQ(count, 4000u);
        EXPECT_EQ(wrong, 0u) << "entities whose update count is not " << updates;
    }
};

TEST_F(ParallelGameCodeTest, ParallelQueriesRunOnEveryThread) {
    std::string error;
    ASSERT_EQ(loader.ThreadCount(), 4u);
    ASSERT_TRUE(game.Load(Bytes(k_game_parallel_wasm, k_game_parallel_wasm_size), "parallel", error)) << error;
    game.BeginPlay();
    ASSERT_TRUE(game.Update(0.05f, error)) << error; // Start (data intact on every thread) + the first Update
    ExpectParticles(1);
    // Worker participation depends on scheduling: keep updating until a worker has run a chunk.
    i32 updates = 1;
    while (game.Host().Parallel().chunksOnWorkers == 0 && updates < 200) {
        ASSERT_TRUE(game.Update(0.05f, error)) << error;
        ++updates;
    }
    EXPECT_GT(game.Host().Parallel().chunksOnWorkers, 0u);
    EXPECT_GT(game.Host().Parallel().chunks, static_cast<u64>(updates)); // several chunks per query
    ExpectParticles(updates);

    // Hot reloads with workers: every thread's table slots are reused (plateau), state is kept.
    ASSERT_TRUE(game.Load(Bytes(k_game_parallel_wasm, k_game_parallel_wasm_size), "parallel", error)) << error;
    const u32 tableSize = loader.FunctionTableSize();
    for (int i = 0; i < 20; ++i) {
        ASSERT_TRUE(game.Load(Bytes(k_game_parallel_wasm, k_game_parallel_wasm_size), "parallel", error)) << error;
        ASSERT_TRUE(game.Update(0.05f, error)) << error;
        ++updates;
    }
    EXPECT_EQ(loader.FunctionTableSize(), tableSize);
    ExpectParticles(updates);
    game.Unload();
    EXPECT_EQ(loader.LoadedCount(), 0u);
}

TEST_F(ParallelGameCodeTest, HostCallsInsideAParallelQueryStopTheSystem) {
    std::string error;
    ASSERT_TRUE(game.Load(Bytes(k_game_parallel_misuse_wasm, k_game_parallel_misuse_wasm_size), "misuse", error)) << error;
    for (int round = 0; round < 3; ++round) { // the stacks are reset after each failure
        game.BeginPlay();
        error.clear();
        EXPECT_FALSE(game.Update(0.05f, error));
        EXPECT_NE(error.find("system 'Misuse'"), std::string::npos) << error;
        EXPECT_NE(error.find("Create cannot be called inside ParallelEach"), std::string::npos) << error;
        EXPECT_TRUE(game.Failed());
    }
    // The module is still usable: a reload with the well-behaved version runs.
    ASSERT_TRUE(game.Load(Bytes(k_game_parallel_wasm, k_game_parallel_wasm_size), "parallel", error)) << error;
    game.BeginPlay();
    ASSERT_TRUE(game.Update(0.05f, error)) << error;
}

// The starter game code (sdk/templates/game.cpp): its Rider follows a curve through the ABI 4 curve queries,
// called from ParallelEach on the workers.
TEST_F(ParallelGameCodeTest, StarterRiderFollowsTheCurve) {
    RegisterSceneComponents(registry);
    GeometryLibrary library;
    CurveData ring;
    ring.kind = CurveKind::BSpline;
    ring.degree = 3;
    ring.closed = true;
    for (int i = 0; i < 8; ++i) {
        const f64 a = 6.283185307179586 * i / 8.0;
        ring.points.emplace_back(4.0 * std::cos(a), 0.5, 4.0 * std::sin(a), 1.0);
    }
    const u32 curve = library.AddCurve("assets/curves/Path.vtcurve", ring);
    ASSERT_NE(curve, 0u);
    game.Host().SetGeometry(&library);
    const VtModuleHost& api = game.Host().Host();
    EXPECT_EQ(api.curveFind(api.context, "assets/curves/Path.vtcurve"), curve);
    EXPECT_EQ(api.curveFind(api.context, "missing"), 0u);

    std::string error;
    ASSERT_TRUE(game.Load(Bytes(k_game_template_wasm, k_game_template_wasm_size), "template", error)) << error;
    const auto rider = registry.FindByName("Rider");
    ASSERT_TRUE(rider.has_value());
    const Entity e = world.Create();
    world.Add(e, LocalTransform{glm::vec3(3.0f, 0.5f, 0.0f), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    registry.Info(*rider).Construct(world.AddRaw(e, *rider)); // speed 2.5
    game.BeginPlay();
    ASSERT_TRUE(game.Update(0.0f, error)) << error; // Start: snaps to the closest point
    const CurveAsset& asset = *library.Curve(curve);
    glm::vec3 previous = world.GetConst<LocalTransform>(e)->position;
    for (int i = 0; i < 30; ++i) {
        ASSERT_TRUE(game.Update(0.1f, error)) << error;
        const LocalTransform& t = *world.GetConst<LocalTransform>(e);
        // On the curve, 0.25 m further each step (speed 2.5 m/s), facing along it.
        const ClosestPoint closest = FindClosestPoint(asset.nurbs, glm::dvec3(t.position));
        EXPECT_LT(closest.distance, 1e-3);
        EXPECT_NEAR(glm::distance(t.position, previous), 0.25f, 0.01f);
        const CurveSample sample = EvaluateCurve(asset.nurbs, closest.t, 1);
        EXPECT_GT(glm::dot(t.rotation * glm::vec3(0, 0, -1), glm::normalize(glm::vec3(sample.d1))), 0.99f);
        previous = t.position;
    }
    game.Unload();
}

#else

TEST(GameCode, NeedsWebAssembly) {
    EXPECT_FALSE(ModuleLoader::IsSupported());
}

#endif

} // namespace
} // namespace vt
