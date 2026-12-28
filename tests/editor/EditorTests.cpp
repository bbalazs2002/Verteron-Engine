#include <gtest/gtest.h>

#include <glm/gtc/quaternion.hpp>
#include <imgui.h>
#include <imgui_impl_null.h>

#include "core/EditorContext.h"
#include "core/EditorSelfTest.h"
#include "core/EditorShell.h"
#include "core/EditorTheme.h"
#include "core/LogCapture.h"
#include "core/Log.h"
#include "panels/BuiltinPanels.h"
#include "scene/Animation.h"
#include "scene/SceneComponents.h"

namespace vt::editor {
namespace {

bool Near(glm::vec3 a, glm::vec3 b) {
    return glm::length(a - b) < 1e-4f;
}

// A small version of the demo hierarchy with the names the self-test looks for.
void BuildTestScene(World& world) {
    auto node = [&](const char* name, glm::vec3 position, Entity parent) {
        const Entity e = world.Create();
        world.Add(e, Name{name});
        world.Add(e, LocalTransform{position});
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        return e;
    };
    const Entity sun = node("Sun", {0, 4, 0}, kNullEntity);
    world.Add(sun, MeshRenderer{1, 1, true});
    world.Add(sun, Light{});
    for (int i = 1; i <= 3; ++i) {
        const std::string index = std::to_string(i);
        const Entity orbit = node(("Orbit " + index).c_str(), {0, 0, 0}, kNullEntity);
        world.Add(orbit, Spin{glm::vec3(0, 1, 0), 0.5f * static_cast<f32>(i)});
        const Entity planet = node(("Planet " + index).c_str(), {3.0f * static_cast<f32>(i), 0, 0}, orbit);
        world.Add(planet, MeshRenderer{1, 2, true});
        node(("Moon " + index).c_str(), {1, 0, 0}, planet);
    }
}

struct EditorFixture : ::testing::Test {
    EditorFixture() : world(registry), context(world, catalog) {
        registry.Register<LocalTransform>();
        registry.Register<Parent>();
        registry.Register<MeshRenderer>();
        registry.Register<Light>();
        registry.Register<Name>();
        registry.Register<Spin>();
        context.AddSystem([](World& w, f32 dt) { UpdateSpin(w, dt); });
        context.ReplaceScene(BuildTestScene);
    }
    Entity Find(std::string_view name) const {
        Entity found;
        world.ForEachEntity([&](Entity e) {
            const Name* n = world.GetConst<Name>(e);
            if (n != nullptr && n->value.View() == name) {
                found = e;
            }
        });
        return found;
    }

    ComponentRegistry registry;
    World world;
    AssetCatalog catalog;
    EditorContext context;
};

TEST_F(EditorFixture, EditsAreUndoable) {
    const Entity planet = Find("Planet 2");
    LocalTransform moved = *world.GetConst<LocalTransform>(planet);
    moved.position.y = 5.0f;
    context.EditComponent(planet, moved, false);
    EXPECT_EQ(world.GetConst<LocalTransform>(planet)->position.y, 5.0f);
    EXPECT_TRUE(context.Undo().CanUndo());
    context.UndoLast();
    EXPECT_EQ(world.GetConst<LocalTransform>(planet)->position.y, 0.0f);
    context.RedoLast();
    EXPECT_EQ(world.GetConst<LocalTransform>(planet)->position.y, 5.0f);
}

TEST_F(EditorFixture, ContinuousEditsMerge) {
    const Entity planet = Find("Planet 1");
    const usize before = context.Undo().Size();
    for (int i = 0; i < 10; ++i) {
        LocalTransform t = *world.GetConst<LocalTransform>(planet);
        t.position.x += 1.0f;
        context.EditComponent(planet, t, true);
    }
    context.EndContinuousEdit();
    EXPECT_EQ(context.Undo().Size(), before + 1);
    context.UndoLast();
    EXPECT_EQ(world.GetConst<LocalTransform>(planet)->position.x, 3.0f);
}

TEST_F(EditorFixture, AddAndRemoveComponentsAreUndoable) {
    const Entity moon = Find("Moon 1");
    context.Execute(MakeSetComponent(world, moon, Spin{}, false, "Add Spin"));
    EXPECT_NE(world.GetConst<Spin>(moon), nullptr);
    context.UndoLast();
    EXPECT_EQ(world.GetConst<Spin>(moon), nullptr);
    context.Execute(MakeRemoveComponent<Name>(world, moon, "Remove Name"));
    EXPECT_EQ(world.GetConst<Name>(moon), nullptr);
    context.UndoLast();
    ASSERT_NE(world.GetConst<Name>(moon), nullptr);
    EXPECT_EQ(world.GetConst<Name>(moon)->value.View(), "Moon 1");
}

TEST_F(EditorFixture, CreateDeleteAndDuplicate) {
    const usize count = world.EntityCount();
    const Entity created = context.CreateEmpty("Thing", kNullEntity, glm::vec3(1, 2, 3));
    EXPECT_EQ(world.EntityCount(), count + 1);
    EXPECT_EQ(context.GetSelection().Primary(), created);
    EXPECT_TRUE(Near(world.GetConst<LocalTransform>(created)->position, glm::vec3(1, 2, 3)));
    context.UndoLast();
    EXPECT_FALSE(world.IsAlive(created));
    context.RedoLast();
    EXPECT_TRUE(world.IsAlive(created)); // the same entity comes back

    const Entity orbit = Find("Orbit 2");
    context.GetSelection().Set(orbit);
    context.DuplicateSelection();
    EXPECT_EQ(world.EntityCount(), count + 1 + 3);
    const Entity copy = context.GetSelection().Primary();
    EXPECT_EQ(world.GetConst<Name>(copy)->value.View(), "Orbit 2 (copy)");
    // The copy's children point at the copy, not at the original.
    context.MarkSceneChanged();
    ASSERT_EQ(context.Hierarchy().ChildrenOf(copy).size(), 1u);

    context.GetSelection().Set(orbit);
    context.DeleteSelection();
    EXPECT_FALSE(world.IsAlive(orbit));
    EXPECT_TRUE(context.GetSelection().Empty());
    context.UndoLast();
    EXPECT_TRUE(world.IsAlive(orbit));
    EXPECT_EQ(ParentOf(world, Find("Planet 2")), orbit);
}

TEST_F(EditorFixture, ReparentKeepsWorldTransformAndRejectsCycles) {
    const Entity planet = Find("Planet 3");
    const Entity orbit = Find("Orbit 3");
    const Entity sun = Find("Sun");
    const glm::vec3 before(WorldMatrix(world, planet)[3]);
    context.Reparent(planet, sun);
    EXPECT_EQ(ParentOf(world, planet), sun);
    EXPECT_TRUE(Near(glm::vec3(WorldMatrix(world, planet)[3]), before));
    const usize size = context.Undo().Size();
    context.Reparent(sun, Find("Moon 3")); // the moon is under the sun now: refused
    EXPECT_EQ(context.Undo().Size(), size);
    EXPECT_TRUE(ParentOf(world, sun).IsNull());
    context.UndoLast();
    EXPECT_EQ(ParentOf(world, planet), orbit);
}

TEST_F(EditorFixture, PlayAndStopRestoreTheScene) {
    const Entity orbit = Find("Orbit 1");
    const glm::quat start = world.GetConst<LocalTransform>(orbit)->rotation;
    const usize count = world.EntityCount();
    context.Play();
    for (int i = 0; i < 30; ++i) {
        context.Tick(1.0f / 60.0f);
    }
    EXPECT_LT(std::abs(glm::dot(world.GetConst<LocalTransform>(orbit)->rotation, start)), 0.9999f);
    context.CreateEmpty("Temporary", kNullEntity);
    context.Pause();
    const glm::quat paused = world.GetConst<LocalTransform>(orbit)->rotation;
    context.Tick(1.0f);
    EXPECT_GT(std::abs(glm::dot(world.GetConst<LocalTransform>(orbit)->rotation, paused)), 0.999999f);
    context.Stop();
    EXPECT_GT(std::abs(glm::dot(world.GetConst<LocalTransform>(orbit)->rotation, start)), 0.999999f);
    EXPECT_EQ(world.EntityCount(), count);
    EXPECT_FALSE(context.Undo().CanUndo());
    EXPECT_EQ(context.Mode(), EditorMode::Edit);
}

TEST_F(EditorFixture, SelfTestPassesWithoutAViewport) {
    EditorSelfTest test;
    int steps = 0;
    while (test.Step(context) && steps < 1000) {
        context.Tick(1.0f / 60.0f);
        ++steps;
    }
    EXPECT_TRUE(test.Passed()) << (test.Failures().empty() ? "" : test.Failures().front());
    EXPECT_GT(test.Checks(), 20u);
}

TEST(EditorCamera, OrbitKeepsTheDistanceAndFrameCentres) {
    EditorCamera camera;
    camera.LookAt(glm::vec3(0, 0, 10), glm::vec3(0));
    const u64 revision = camera.Revision();
    camera.Orbit(glm::vec2(120.0f, 40.0f));
    EXPECT_NE(camera.Revision(), revision);
    EXPECT_NEAR(glm::length(camera.Position() - camera.Pivot()), 10.0f, 1e-3f);
    camera.Frame(glm::vec3(5, 1, 2), 1.0f);
    EXPECT_TRUE(Near(camera.Pivot(), glm::vec3(5, 1, 2)));
    // The pivot projects to the centre of the screen.
    const glm::vec4 clip = camera.Projection(1.5f) * camera.View() * glm::vec4(5, 1, 2, 1);
    EXPECT_NEAR(clip.x / clip.w, 0.0f, 1e-3f);
    EXPECT_NEAR(clip.y / clip.w, 0.0f, 1e-3f);
}

// A fake GPU side so that every panel (also the viewport) can be drawn headlessly.
class FakeViewport final : public IViewportRenderer {
public:
    void SetSize(u32 width, u32 height) override { w = width; h = height; }
    u32 Width() const override { return w; }
    u32 Height() const override { return h; }
    bool HasImage() const override { return true; }
    ImTextureID Texture() const override { return ImTextureID{1}; }
    void RequestPick(u32, u32) override { picks++; }
    std::optional<Entity> TakePickResult() override { return std::nullopt; }
    void Invalidate() override {}
    std::string_view BackendName() const override { return "Fake"; }
    std::vector<RenderPassInfo> Passes() const override { return {{"Fake pass", true, "detail", true}}; }
    u32 RenderableCount() const override { return 4; }
    std::optional<u32> VisibleCount() const override { return 3u; }
    u32 w = 0, h = 0, picks = 0;
};

TEST_F(EditorFixture, ShellDrawsEveryPanelHeadlessly) {
    auto log = std::make_shared<LogBuffer>();
    log->Append(LogLevel::Info, "hello");
    log->Append(LogLevel::Warning, "careful");
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui_ImplNullPlatform_Init();
    ImGui_ImplNullRender_Init();
    io.DisplaySize = ImVec2(1600, 900);
    EditorTheme::Apply(1.0f);
    EditorTheme::LoadFonts(VT_EDITOR_FONT_DIR, 1.0f);

    FakeViewport viewport;
    context.SetViewport(&viewport);
    PanelRegistry panels;
    RegisterBuiltinPanels(panels, log);
    EXPECT_EQ(panels.Entries().size(), 6u);
    {
        EditorShell shell(context, panels);
        shell.LoadLayout();
        context.GetSelection().Set(Find("Planet 1"));
        for (int frame = 0; frame < 4; ++frame) {
            ImGui_ImplNullRender_NewFrame();
            ImGui_ImplNullPlatform_NewFrame();
            io.DeltaTime = 1.0f / 60.0f;
            ImGui::NewFrame();
            shell.Draw();
            ImGui::Render();
            ImGui_ImplNullRender_RenderDrawData(ImGui::GetDrawData());
        }
        EXPECT_GT(ImGui::GetDrawData()->TotalVtxCount, 1000);
        // The default layout docked the viewport and the viewport panel sized the renderer.
        EXPECT_GT(viewport.Width(), 100u);
        EXPECT_GT(viewport.Height(), 100u);
    }
    panels.Clear();
    context.SetViewport(nullptr);
    ImGui_ImplNullRender_Shutdown();
    ImGui_ImplNullPlatform_Shutdown();
    ImGui::DestroyContext();
}

} // namespace
} // namespace vt::editor
