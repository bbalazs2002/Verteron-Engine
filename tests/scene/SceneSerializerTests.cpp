#include <gtest/gtest.h>

#include "asset/AssetCatalog.h"
#include <cstring>

#include "ecs/World.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"

namespace vt {
namespace {

struct SceneFixture {
    ComponentRegistry registry;
    World world{registry};
    AssetCatalog catalog;
    SceneFixture() {
        registry.Register<LocalTransform>();
        registry.Register<Parent>();
        registry.Register<MeshRenderer>();
        registry.Register<Light>();
        registry.Register<Name>();
        catalog.SetMeshName(3, "assets/rock/Rock.0");
        catalog.SetMaterialName(7, "assets/rock/Granite");
    }
};

TEST(SceneSerializer, RoundTripRemapsEntitiesAndAssets) {
    SceneFixture a;
    const Entity filler = a.world.Create(); // the saved ids must not depend on runtime indices
    a.world.Destroy(filler);
    const Entity root = a.world.Create();
    a.world.Add(root, LocalTransform{glm::vec3(1, 2, 3)});
    a.world.Add(root, Name{"Root"});
    const Entity child = a.world.Create();
    a.world.Add(child, LocalTransform{glm::vec3(0, 1, 0)});
    a.world.Add(child, Parent{root});
    a.world.Add(child, MeshRenderer{3, 7, false});
    const JsonValue saved = SaveScene(a.world, a.catalog);

    // A new session: different runtime ids for the same assets, some entities already present.
    SceneFixture b;
    b.catalog.Clear();
    b.catalog.SetMeshName(11, "assets/rock/Rock.0");
    b.catalog.SetMaterialName(2, "assets/rock/Granite");
    b.world.Create();
    b.world.Create();
    const SceneLoadResult loaded = LoadScene(b.world, saved, b.catalog);
    ASSERT_TRUE(loaded.ok) << loaded.error;
    EXPECT_TRUE(loaded.warnings.empty());
    ASSERT_EQ(loaded.entities.size(), 2u);
    const Entity newRoot = loaded.entities[0];
    const Entity newChild = loaded.entities[1];
    EXPECT_EQ(b.world.GetConst<LocalTransform>(newRoot)->position, glm::vec3(1, 2, 3));
    EXPECT_EQ(b.world.GetConst<Name>(newRoot)->value.View(), "Root");
    EXPECT_EQ(b.world.GetConst<Parent>(newChild)->entity, newRoot);
    const MeshRenderer* renderer = b.world.GetConst<MeshRenderer>(newChild);
    ASSERT_NE(renderer, nullptr);
    EXPECT_EQ(renderer->mesh, 11u);
    EXPECT_EQ(renderer->material, 2u);
    EXPECT_FALSE(renderer->castShadows);
    // Loading into an empty world and saving again gives the same document.
    SceneFixture c;
    c.catalog.Clear();
    c.catalog.SetMeshName(11, "assets/rock/Rock.0");
    c.catalog.SetMaterialName(2, "assets/rock/Granite");
    const SceneLoadResult again = LoadScene(c.world, saved, c.catalog);
    ASSERT_TRUE(again.ok);
    EXPECT_EQ(WriteJson(SaveScene(c.world, c.catalog)), WriteJson(saved));
}

TEST(SceneSerializer, UnknownAssetsTypesAndReferencesAreWarnings) {
    SceneFixture f;
    const char* text = R"({"format": "verteron.scene", "version": 1, "entities": [
        {"id": 5, "components": [
            {"type": "vt::MeshRenderer", "version": 2, "fields": {"mesh": "missing", "material": "assets/rock/Granite"}},
            {"type": "vt::Parent", "version": 1, "fields": {"entity": 99}},
            {"type": "FutureThing", "version": 1, "fields": {}}]}]})";
    JsonValue json;
    std::string error;
    ASSERT_TRUE(ParseJson(text, json, error)) << error;
    const SceneLoadResult loaded = LoadScene(f.world, json, f.catalog);
    ASSERT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.warnings.size(), 3u);
    const Entity e = loaded.entities.at(0);
    ASSERT_NE(f.world.GetConst<MeshRenderer>(e), nullptr);
    ASSERT_NE(f.world.GetConst<Parent>(e), nullptr);
    EXPECT_EQ(f.world.GetConst<MeshRenderer>(e)->mesh, 0u);
    EXPECT_EQ(f.world.GetConst<MeshRenderer>(e)->material, 7u);
    EXPECT_TRUE(f.world.GetConst<Parent>(e)->entity.IsNull());
}

TEST(SceneSerializer, RejectsOtherDocumentsWithoutCreatingEntities) {
    SceneFixture f;
    JsonValue json;
    std::string error;
    ASSERT_TRUE(ParseJson(R"({"format": "something", "version": 1, "entities": []})", json, error));
    EXPECT_FALSE(LoadScene(f.world, json, f.catalog).ok);
    ASSERT_TRUE(ParseJson(R"({"format": "verteron.scene", "version": 1, "entities": [{"id": 1}, {"id": 1}]})", json, error));
    const SceneLoadResult duplicate = LoadScene(f.world, json, f.catalog);
    EXPECT_FALSE(duplicate.ok);
    ASSERT_TRUE(ParseJson(R"({"format": "verteron.scene", "version": 99, "entities": []})", json, error));
    EXPECT_FALSE(LoadScene(f.world, json, f.catalog).ok);
    EXPECT_EQ(f.world.EntityCount(), 0u);
}

TEST(SceneSerializer, KeepsComponentsOfUnloadedGameCodeUntilTheirTypeExists) {
    SceneFixture f;
    JsonValue scene;
    std::string error;
    ASSERT_TRUE(ParseJson(R"({"format":"verteron.scene","version":1,"entities":[
        {"id":0,"components":[{"type":"vt::Name","version":1,"fields":{"value":"Player"}},
                              {"type":"game::Health","version":1,"fields":{"current":75.0,"target":1}}]},
        {"id":1,"components":[{"type":"vt::Name","version":1,"fields":{"value":"Enemy"}}]}]})",
                          scene, error))
        << error;
    SceneLoadResult loaded = LoadScene(f.world, scene, f.catalog);
    ASSERT_TRUE(loaded.ok) << loaded.error;
    ASSERT_EQ(loaded.unknown.size(), 1u);
    EXPECT_EQ(loaded.unknown[0].type, "game::Health");

    // Saving without the type writes the component back unchanged.
    const std::string text = WriteJson(SaveScene(f.world, f.catalog, loaded.unknown));
    EXPECT_NE(text.find("game::Health"), std::string::npos);
    EXPECT_NE(text.find("75"), std::string::npos);

    // Once the game code registers the type, the kept data is added (references resolved by the file's ids).
    RuntimeComponentDesc desc;
    desc.name = "game::Health";
    desc.size = 12;
    desc.alignment = 4;
    desc.fields = {{"current", FieldType::F32, 0, 4, {}}, {"target", FieldType::Entity, 4, 8, {}}};
    ASSERT_TRUE(f.registry.RegisterRuntime(desc, error).has_value()) << error;
    const PendingComponent& kept = loaded.unknown[0];
    ASSERT_TRUE(AddSceneComponent(f.world, kept.entity, kept.component, f.catalog, kept.localIds.get(), nullptr));
    const ComponentId id = *f.registry.FindByName("game::Health");
    const auto* data = static_cast<const u8*>(f.world.GetRaw(kept.entity, id, false));
    f32 current = 0.0f;
    Entity target;
    std::memcpy(&current, data, 4);
    std::memcpy(&target, data + 4, 8);
    EXPECT_FLOAT_EQ(current, 75.0f);
    EXPECT_EQ(target, loaded.entities[1]);
    // Now the type exists, so it is saved from the world and not twice.
    const std::string again = WriteJson(SaveScene(f.world, f.catalog, loaded.unknown));
    EXPECT_EQ(again.find("game::Health"), again.rfind("game::Health"));
}

} // namespace
} // namespace vt
