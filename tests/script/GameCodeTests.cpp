// GameCode with real game modules built by the SDK (WebAssembly only): load, run, hot reload with state
// transfer, a trapping system, and a failed reload that keeps the previous module.

#include <gtest/gtest.h>

#include <cstring>
#include <span>
#include <string>

#include "scene/SceneComponents.h"
#include "script/GameCode.h"

#if VT_TEST_MODULE_FIXTURES
extern const unsigned char k_game_v1_wasm[];
extern const std::size_t k_game_v1_wasm_size;
extern const unsigned char k_game_v2_wasm[];
extern const std::size_t k_game_v2_wasm_size;
extern const unsigned char k_game_trap_wasm[];
extern const std::size_t k_game_trap_wasm_size;
extern const unsigned char k_game_fail_wasm[];
extern const std::size_t k_game_fail_wasm_size;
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

#else

TEST(GameCode, NeedsWebAssembly) {
    EXPECT_FALSE(ModuleLoader::IsSupported());
}

#endif

} // namespace
} // namespace vt
