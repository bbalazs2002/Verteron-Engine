#include <gtest/gtest.h>

#include "asset/AssetCatalog.h"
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

} // namespace
} // namespace vt
