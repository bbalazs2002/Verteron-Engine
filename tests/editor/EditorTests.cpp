#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <gtest/gtest.h>

#include <glm/gtc/quaternion.hpp>
#include <imgui.h>
#include <imgui_impl_null.h>
#include <imgui_internal.h>
#include <ImGuizmo.h>

#include "core/DemoProject.h"
#include "core/EditorContext.h"
#include "core/GeometryEditor.h"
#include "core/EditorSelfTest.h"
#include "core/EditorShell.h"
#include "core/EditorTheme.h"
#include "core/LogCapture.h"
#include "core/ProjectFiles.h"
#include "core/ProjectSession.h"
#include "core/Log.h"
#include "core/GameCodeController.h"
#include "core/SampleGame.h"
#include "core/serialization/Json.h"
#include "animation/AnimationComponents.h"
#include "ui/UiComponents.h"
#include "core/InterfaceScale.h"
#include "panels/BuiltinPanels.h"
#include "panels/CameraPreviewPanel.h"
#include "panels/OutputLogPanel.h"
#include "panels/CodeEditorPanel.h"
#include "panels/InputPanel.h"
#include "core/EntityType.h"
#include "panels/FileManagerView.h"
#include "platform/PlatformServices.h"
#include "physics/PhysicsComponents.h"
#include "animation/Animator.h"
#include "scene/Animation.h"
#include "scene/CameraView.h"
#include "scene/Particles.h"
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

TEST_F(EditorFixture, CutCopyAndPasteEntities) {
    const Entity a = context.CreateEmpty("A", kNullEntity, glm::vec3(2.0f, 0.0f, 0.0f));
    const Entity child = context.CreateEmpty("Child", a, glm::vec3(0.0f, 1.0f, 0.0f));
    const Entity target = context.CreateEmpty("Target", kNullEntity, glm::vec3(10.0f, 0.0f, 0.0f));
    EXPECT_FALSE(context.CanPaste());

    // Cut: the subtree goes, the clipboard keeps a copy; undo of the cut brings the originals back.
    const usize count = world.EntityCount();
    context.GetSelection().Set(a);
    context.CutSelection();
    EXPECT_FALSE(world.IsAlive(a));
    EXPECT_TRUE(context.CanPaste());
    EXPECT_EQ(world.EntityCount(), count - 2);

    // Paste under another parent: one undo step, the world placement kept, the child follows its copy.
    const usize undoBefore = context.Undo().Size();
    context.Paste(target);
    EXPECT_EQ(context.Undo().Size(), undoBefore + 1);
    const Entity pasted = context.GetSelection().Primary();
    ASSERT_TRUE(world.IsAlive(pasted));
    EXPECT_EQ(world.GetConst<Name>(pasted)->value.View(), "A");
    EXPECT_EQ(ParentOf(world, pasted), target);
    EXPECT_TRUE(Near(glm::vec3(WorldMatrix(world, pasted)[3]), glm::vec3(2.0f, 0.0f, 0.0f)));
    context.MarkSceneChanged();
    const std::vector<Entity> children = context.Hierarchy().ChildrenOf(pasted);
    ASSERT_EQ(children.size(), 1u);
    EXPECT_EQ(world.GetConst<Name>(children[0])->value.View(), "Child");
    EXPECT_TRUE(Near(glm::vec3(WorldMatrix(world, children[0])[3]), glm::vec3(2.0f, 1.0f, 0.0f)));

    // The clipboard pastes again (next to the selection: under Target), and undo removes only the paste.
    context.Paste(context.PasteParent());
    const Entity second = context.GetSelection().Primary();
    EXPECT_NE(second, pasted);
    EXPECT_EQ(ParentOf(world, second), target);
    context.UndoLast();
    EXPECT_FALSE(world.IsAlive(second));
    EXPECT_TRUE(world.IsAlive(pasted));

    // Copy leaves the original; a copied child with its selected parent is copied once.
    const Entity both[] = {pasted, children[0]};
    context.GetSelection().Set(std::span<const Entity>(both));
    context.CopySelection();
    EXPECT_TRUE(world.IsAlive(pasted));
    const usize before = world.EntityCount();
    context.Paste(kNullEntity);
    EXPECT_EQ(world.EntityCount(), before + 2);
    EXPECT_TRUE(ParentOf(world, context.GetSelection().Primary()).IsNull());
    (void)child;
}

TEST_F(EditorFixture, PhysicsPresetsMakeCollidersAndBodies) {
    catalog.AddPrototype({"Cube", 3, 1});
    const Entity ground = context.CreatePhysicsObject(PhysicsPreset::Ground, kNullEntity);
    ASSERT_NE(world.GetConst<Collider>(ground), nullptr);
    EXPECT_EQ(world.GetConst<RigidBody>(ground), nullptr); // static
    EXPECT_EQ(world.GetConst<MeshRenderer>(ground)->mesh, 3u);
    EXPECT_GT(world.GetConst<LocalTransform>(ground)->scale.x, 1.0f);
    const Entity ball = context.CreatePhysicsObject(PhysicsPreset::Ball, kNullEntity);
    EXPECT_EQ(world.GetConst<Collider>(ball)->shape, static_cast<u32>(ColliderShape::Sphere));
    EXPECT_EQ(world.GetConst<RigidBody>(ball)->motion, static_cast<u32>(BodyMotion::Dynamic));
    EXPECT_EQ(world.GetConst<MeshRenderer>(ball), nullptr); // no Sphere prototype in this catalog
    context.UndoLast();
    EXPECT_FALSE(world.IsAlive(ball));
}

TEST_F(EditorFixture, AnimationKeysAreUndoableAndFollowNamePaths) {
    AnimationLibrary library;
    AnimationEditor animation(library, catalog);
    context.SetAnimation(&animation);
    const Entity door = context.CreateEmpty("Door", kNullEntity);
    const Entity hinge = context.CreateEmpty("Hinge", door, glm::vec3(1, 0, 0));
    const Entity twin = context.CreateEmpty("Twin", door);
    EXPECT_EQ(AnimationEditor::PathFrom(world, door, hinge), std::optional<std::string>("Hinge"));
    EXPECT_EQ(AnimationEditor::PathFrom(world, door, door), std::optional<std::string>(""));
    EXPECT_FALSE(AnimationEditor::PathFrom(world, hinge, door)); // not below
    context.Rename(twin, "Hinge");
    EXPECT_FALSE(AnimationEditor::PathFrom(world, door, hinge)); // two siblings named Hinge
    context.Rename(twin, "Twin");

    const u32 clip = animation.CreateClip();
    ASSERT_NE(clip, 0u);
    EXPECT_EQ(catalog.FindAsset(AssetKind::Animation, *animation.ClipName(clip)), clip);
    Animator animator;
    animator.clip = clip;
    context.EditComponent(door, animator, false, "Add Animator");
    EXPECT_EQ(AnimationEditor::AnimatorOf(world, hinge), door);

    AnimationClip keyed = library.Get(clip)->clip;
    std::string error;
    const ComponentId transform = registry.IdOf<LocalTransform>();
    ASSERT_TRUE(AnimationEditor::AddKey(world, keyed, door, hinge, transform, "position", 0.0f, error)) << error;
    world.Get<LocalTransform>(hinge)->position = glm::vec3(1, 2, 0);
    ASSERT_TRUE(AnimationEditor::AddKey(world, keyed, door, hinge, transform, "position", 1.0f, error)) << error;
    EXPECT_FALSE(AnimationEditor::AddKey(world, keyed, door, hinge, transform, "nothing", 1.0f, error));
    context.Execute(animation.MakeEdit(clip, keyed, "Key", false));
    ASSERT_EQ(library.Get(clip)->clip.tracks.size(), 1u);
    EXPECT_EQ(library.Get(clip)->clip.tracks[0].target, "Hinge");

    ApplyClip(world, door, library.Get(clip)->clip, 0.5f); // the panel's preview
    EXPECT_NEAR(world.Get<LocalTransform>(hinge)->position.y, 1.0f, 1e-5f);
    context.UndoLast();
    EXPECT_TRUE(library.Get(clip)->clip.tracks.empty());
    context.RedoLast();
    EXPECT_EQ(library.Get(clip)->clip.tracks.size(), 1u);
    context.SetAnimation(nullptr);
}

TEST_F(EditorFixture, GroupingMovesTheSelectionIntoANewGroupAsOneStep) {
    const Entity a = context.CreateEmpty("A", kNullEntity, glm::vec3(2.0f, 0.0f, 0.0f));
    const Entity b = context.CreateEmpty("B", kNullEntity, glm::vec3(4.0f, 2.0f, 0.0f));
    const Entity child = context.CreateEmpty("Child", a, glm::vec3(0.0f, 1.0f, 0.0f));
    const Entity selection[] = {a, b, child}; // the child goes with its selected parent
    context.GetSelection().Set(std::span<const Entity>(selection));
    const usize undoBefore = context.Undo().Size();
    const Entity group = context.GroupSelection();
    ASSERT_TRUE(world.IsAlive(group));
    EXPECT_EQ(world.GetConst<Name>(group)->value.View(), "Group");
    EXPECT_EQ(context.Undo().Size(), undoBefore + 1);
    EXPECT_EQ(ParentOf(world, a), group);
    EXPECT_EQ(ParentOf(world, b), group);
    EXPECT_EQ(ParentOf(world, child), a);
    EXPECT_EQ(glm::vec3(WorldMatrix(world, group)[3]), glm::vec3(3.0f, 1.0f, 0.0f)); // the centre
    EXPECT_EQ(glm::vec3(WorldMatrix(world, b)[3]), glm::vec3(4.0f, 2.0f, 0.0f));     // world places kept
    EXPECT_EQ(context.GetSelection().Primary(), group);
    EXPECT_EQ(EntityTypeName(world, group, true, nullptr), "Group");
    EXPECT_EQ(EntityTypeName(world, b, false, nullptr), "Empty");

    context.UndoLast();
    EXPECT_FALSE(world.IsAlive(group));
    EXPECT_TRUE(ParentOf(world, a).IsNull());
    EXPECT_EQ(glm::vec3(WorldMatrix(world, b)[3]), glm::vec3(4.0f, 2.0f, 0.0f));
    context.RedoLast();
    EXPECT_TRUE(world.IsAlive(group));
    EXPECT_EQ(ParentOf(world, b), group);

    // Dragging a selected entity moves the whole selection (one undo step).
    const Entity target = context.CreateEmpty("Target", kNullEntity);
    const Entity moved[] = {a, b};
    context.GetSelection().Set(std::span<const Entity>(moved));
    context.MoveInto(b, target);
    EXPECT_EQ(ParentOf(world, a), target);
    EXPECT_EQ(ParentOf(world, b), target);
    context.UndoLast();
    EXPECT_EQ(ParentOf(world, a), group);
    EXPECT_EQ(ParentOf(world, b), group);
}

TEST_F(EditorFixture, InputMapEditsAreUndoableAndTheKeyCaptureHandsOverOneKey) {
    EXPECT_TRUE(context.GetInputMap().actions.empty());
    const u64 revision = context.InputMapRevision();
    const std::string added = InputPanel::AddAction(context);
    EXPECT_EQ(added, "New action");
    EXPECT_EQ(InputPanel::AddAction(context), "New action 2");
    EXPECT_GT(context.InputMapRevision(), revision);
    EXPECT_TRUE(InputPanel::RenameAction(context, "New action", "Jump"));
    EXPECT_FALSE(InputPanel::RenameAction(context, "Jump", "New action 2")); // taken
    EXPECT_FALSE(InputPanel::RenameAction(context, "Jump", ""));
    ASSERT_NE(context.GetInputMap().Find("Jump"), nullptr);
    InputMap edited = context.GetInputMap();
    edited.actions["Jump"].bindings = {{InputSource::Key, 'J', 1.0f}};
    context.EditInputMap(edited, false, "Bind J to Jump");
    context.EditInputMap(edited, false); // unchanged: no undo step
    InputPanel::RemoveAction(context, "Jump");
    EXPECT_EQ(context.GetInputMap().Find("Jump"), nullptr);
    context.UndoLast(); // the removal
    ASSERT_NE(context.GetInputMap().Find("Jump"), nullptr);
    EXPECT_EQ(context.GetInputMap().Find("Jump")->bindings.size(), 1u);
    context.UndoLast(); // the binding
    EXPECT_TRUE(context.GetInputMap().Find("Jump")->bindings.empty());
    context.RedoLast();
    EXPECT_EQ(context.GetInputMap(), edited);
    EXPECT_EQ(InputPanel::AddAction(context, "Jump"), "Jump"); // already there: nothing added
    context.ResetInputMap(); // a new project: empty, no undo step
    EXPECT_TRUE(context.GetInputMap().actions.empty());

    context.SetCapturingKey(true);
    EXPECT_TRUE(context.CapturingKey());
    EXPECT_FALSE(context.TakeCapturedKey().has_value());
    context.CaptureKey('K');
    EXPECT_FALSE(context.CapturingKey());
    EXPECT_EQ(context.TakeCapturedKey(), std::optional<u32>('K'));
    EXPECT_FALSE(context.TakeCapturedKey().has_value());
}

TEST_F(EditorFixture, ScenePhysicsEditsAreUndoableAndPlayRestoresThem) {
    EXPECT_EQ(context.GetScenePhysics(), ScenePhysics{});
    ScenePhysics edited = context.GetScenePhysics();
    edited.gravityStrength = 5.0f;
    context.EditScenePhysics(edited, true);
    edited.gravityStrength = 4.0f;
    context.EditScenePhysics(edited, true); // the same drag: merged
    context.EndContinuousEdit();
    edited.forces.push_back(GlobalForce{});
    context.EditScenePhysics(edited, false, "Add global force");
    EXPECT_EQ(context.GetScenePhysics().forces.size(), 1u);
    context.UndoLast();
    EXPECT_TRUE(context.GetScenePhysics().forces.empty());
    EXPECT_FLOAT_EQ(context.GetScenePhysics().gravityStrength, 4.0f);
    context.UndoLast(); // the whole drag
    EXPECT_FLOAT_EQ(context.GetScenePhysics().gravityStrength, 9.81f);
    context.RedoLast();

    const u64 revision = context.ScenePhysicsRevision();
    context.Play();
    ScenePhysics live = context.GetScenePhysics();
    live.gravityStrength = 1.0f;
    context.EditScenePhysics(live, false);
    EXPECT_GT(context.ScenePhysicsRevision(), revision);
    context.Stop();
    EXPECT_FLOAT_EQ(context.GetScenePhysics().gravityStrength, 4.0f) << "Stop restores the settings";

    context.ReplaceScene([](World&) {});
    EXPECT_EQ(context.GetScenePhysics(), ScenePhysics{}) << "a new scene starts with the defaults";
}

TEST_F(EditorFixture, TypeNamesDescribeComponents) {
    EXPECT_EQ(EntityTypeName(world, Find("Sun"), false, nullptr).find("light") != std::string::npos, true);
    const Entity ball = context.CreateEmpty("Ball", kNullEntity);
    world.Add(ball, MeshRenderer{});
    world.Add(ball, RigidBody{});
    EXPECT_EQ(EntityTypeName(world, ball, false, nullptr), "Mesh · dynamic body");
    const Entity button = context.CreateUiElement(UiPreset::Button, kNullEntity);
    EXPECT_EQ(EntityTypeName(world, button, false, nullptr), "UI button");
}

TEST_F(EditorFixture, UiPresetsNestInUiParents) {
    const Entity panel = context.CreateUiElement(UiPreset::Panel, kNullEntity);
    ASSERT_TRUE(world.Has<UiRect>(panel));
    EXPECT_TRUE(world.Has<UiPanel>(panel));
    const Entity button = context.CreateUiElement(UiPreset::Button, panel);
    EXPECT_EQ(world.GetConst<Parent>(button)->entity, panel);
    EXPECT_TRUE(world.Has<UiButton>(button));
    EXPECT_EQ(world.GetConst<UiText>(button)->text.View(), "Button");
    const Entity emitter = context.CreateParticleEmitter(kNullEntity, {1.0f, 0.0f, 0.0f});
    ASSERT_TRUE(world.Has<ParticleEmitter>(emitter));
    EXPECT_EQ(EntityTypeName(world, emitter, false, nullptr), "Particle emitter");
    EXPECT_TRUE(context.GetSelection().Contains(emitter)); // previews at once
    const Entity slider = context.CreateUiElement(UiPreset::Slider, Find("Sun")); // not a UI parent: a root
    EXPECT_FALSE(world.Has<Parent>(slider));
    context.UndoLast();
    EXPECT_FALSE(world.IsAlive(slider));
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

TEST_F(EditorFixture, GameViewOnlyWhilePlayingWithACamera) {
    EXPECT_TRUE(context.GameView()); // on by default
    const Entity camera = world.Create();
    world.Add(camera, LocalTransform{glm::vec3(0, 2, 5)});
    world.Add(camera, Camera{});
    context.SetGameCamera(FindActiveCameraPose(world));
    EXPECT_FALSE(context.GameViewActive()); // Edit mode: the editor camera
    context.Play();
    EXPECT_TRUE(context.GameViewActive());
    EXPECT_EQ(context.GameCamera()->entity, camera);
    context.SetGameView(false);
    EXPECT_FALSE(context.GameViewActive());
    context.SetGameView(true);
    context.SetGameCamera(std::nullopt); // the scene has no active camera
    EXPECT_FALSE(context.GameViewActive());
    context.Stop();
}

TEST_F(EditorFixture, RestartPlayRestoresTheSceneAndKeepsPlaying) {
    const Entity orbit = Find("Orbit 1");
    const glm::quat start = world.GetConst<LocalTransform>(orbit)->rotation;
    const usize count = world.EntityCount();
    context.Play();
    for (int i = 0; i < 30; ++i) {
        context.Tick(1.0f / 60.0f);
    }
    context.CreateEmpty("Spawned", kNullEntity);
    context.RestartPlay(); // the game code's ResetScene
    EXPECT_EQ(context.Mode(), EditorMode::Play);
    EXPECT_GT(std::abs(glm::dot(world.GetConst<LocalTransform>(orbit)->rotation, start)), 0.999999f);
    EXPECT_EQ(world.EntityCount(), count);
    context.Tick(0.5f); // still running, and the snapshot is still there for Stop
    context.CreateEmpty("Spawned again", kNullEntity);
    context.Stop();
    EXPECT_EQ(world.EntityCount(), count);
    EXPECT_GT(std::abs(glm::dot(world.GetConst<LocalTransform>(orbit)->rotation, start)), 0.999999f);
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

TEST(DemoProject, SampleFilesAreSortedAndTextFilesHaveText) {
    const std::span<const DemoFile> files = DemoProjectFiles();
    ASSERT_FALSE(files.empty());
    for (usize i = 1; i < files.size(); ++i) {
        EXPECT_LT(files[i - 1].path, files[i].path);
    }
    for (const DemoFile& file : files) {
        EXPECT_EQ(IsTextPath(file.path), !file.text.empty()) << file.path;
        if (!file.text.empty()) {
            EXPECT_EQ(file.size, file.text.size()) << file.path;
        }
    }
    const DemoFile* game = FindDemoFile("src/game.cpp");
    ASSERT_NE(game, nullptr);
    EXPECT_NE(game->text.find("VT_COMPONENT(Rider"), std::string_view::npos); // the starter code itself
    EXPECT_EQ(FindDemoFile("src/missing.cpp"), nullptr);
    EXPECT_TRUE(IsTextPath("assets/curves/a.vtcurve"));
    EXPECT_FALSE(IsTextPath("assets/models/column.obj"));
    EXPECT_EQ(DemoUploads().size(), 3u);
}

TEST_F(EditorFixture, CodeEditorOpensPreviewedFilesOnce) {
    CodeEditorPanel panel;
    EXPECT_EQ(panel.ActiveFile(), "src/game.cpp");
    panel.OnEvent(context, PreviewFileEvent{"src/wave.h"});
    panel.OnEvent(context, PreviewFileEvent{"src/wave.h"});
    EXPECT_EQ(panel.OpenFiles().size(), 2u);
    EXPECT_EQ(panel.ActiveFile(), "src/wave.h");
}

class FakeCameraPreview final : public ICameraPreview {
public:
    void Request(Entity camera) override { requested = camera; }
    bool HasImage(Entity camera) const override { return camera == requested; }
    ImTextureID Texture() const override { return ImTextureID{1}; }
    u32 Width() const override { return 160; }
    u32 Height() const override { return 90; }
    Entity requested;
};

TEST_F(EditorFixture, CameraPreviewShowsTheSelectedOrTheActiveCamera) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui_ImplNullPlatform_Init();
    ImGui_ImplNullRender_Init();
    ImGui::GetIO().DisplaySize = ImVec2(800, 600);
    ImGui::GetIO().IniFilename = nullptr; // no imgui.ini from tests
    FakeCameraPreview preview;
    context.SetCameraPreview(&preview);
    CameraPreviewPanel panel;
    auto draw = [&] {
        ImGui_ImplNullRender_NewFrame();
        ImGui_ImplNullPlatform_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowSize(ImVec2(400, 300));
        ImGui::Begin("preview");
        panel.OnGui(context);
        ImGui::End();
        ImGui::Render();
    };
    const Entity sceneCamera = context.CreateCamera(kNullEntity);
    EXPECT_TRUE(world.GetConst<Camera>(sceneCamera)->active); // the scene had none
    context.GetSelection().Set(Find("Sun")); // not a camera: the scene's active camera
    draw();
    EXPECT_EQ(preview.requested, sceneCamera);
    const Entity second = context.CreateCamera(kNullEntity);
    EXPECT_FALSE(world.GetConst<Camera>(second)->active); // the scene keeps its active camera
    EXPECT_EQ(EntityTypeName(world, second, false, nullptr), "Camera");
    draw();
    EXPECT_EQ(preview.requested, second); // the new camera is selected
    // Play (and Pause): no image requested, so no second scene render.
    preview.requested = kNullEntity;
    context.Play();
    draw();
    EXPECT_TRUE(preview.requested.IsNull());
    context.Pause();
    draw();
    EXPECT_TRUE(preview.requested.IsNull());
    context.Stop();
    draw();
    EXPECT_FALSE(preview.requested.IsNull());
    context.SetCameraPreview(nullptr);
    ImGui_ImplNullRender_Shutdown();
    ImGui_ImplNullPlatform_Shutdown();
    ImGui::DestroyContext();
}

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
    GpuLoadGovernor gpuLoad; // the GPU Monitor panel
    gpuLoad.OnCompleted(0.4, 0.0);
    context.SetGpuLoad(&gpuLoad);
    PanelRegistry panels;
    RegisterBuiltinPanels(panels, log);
    EXPECT_EQ(panels.Entries().size(), 14u);
    // The Animation panel with a keyed clip on the selection.
    AnimationLibrary clips;
    AnimationEditor animation(clips, catalog);
    context.SetAnimation(&animation);
    const u32 clip = animation.CreateClip();
    AnimationClip keyed = clips.Get(clip)->clip;
    std::string error;
    ASSERT_TRUE(AnimationEditor::AddKey(world, keyed, Find("Planet 1"), Find("Planet 1"), registry.IdOf<LocalTransform>(),
                                        "position", 0.5f, error)) << error;
    ASSERT_TRUE(clips.Update(clip, keyed));
    Animator animator;
    animator.clip = clip;
    world.Add(Find("Planet 1"), animator);
    ScenePhysics physics;
    physics.forces.push_back(GlobalForce{});
    context.ResetScenePhysics(physics); // the Physics panel draws a force card too
    // The Input panel: a button, an axis and an unbound action, one used by the code, one asked for but missing.
    InputMap inputMap;
    inputMap.actions["Jump"] = InputAction{InputActionKind::Button, "Jump up", {{InputSource::Key, 32, 1.0f}}};
    inputMap.actions["Move X"] = InputAction{InputActionKind::Axis, "", {{InputSource::Key, 'L', 1.0f}, {InputSource::MouseAxis, 0, 0.01f}}};
    inputMap.actions["Wave"] = InputAction{};
    context.ResetInputMap(inputMap);
    context.SetInputUsage(ScanInputUsage({{"src/game.cpp", "auto a = game.Action(\"Jump\"); auto b = game.Action(\"Fly\");"}}));
    for (const char* id : {"settings", "uploads", "physics", "input", "gpumonitor"}) { // closed by default; drawn here too
        ASSERT_NE(panels.Find(id), nullptr) << id;
        panels.Find(id)->open = true;
    }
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
        // Previewing a file (Content Browser > Files in the demo) opens the closed Code Editor panel with a
        // second tab and brings it to the front of its dock (a new window, next to the Viewport).
        EXPECT_EQ(ImGui::FindWindowByName("Code Editor###code"), nullptr);
        context.Events().Post(PreviewFileEvent{"scenes/main.vtscene"});
        context.Events().Post(BrowseFolderEvent{"assets"}); // a second focus request in the same frame
        for (int frame = 0; frame < 6; ++frame) {
            ImGui_ImplNullRender_NewFrame();
            ImGui_ImplNullPlatform_NewFrame();
            ImGui::NewFrame();
            shell.Draw();
            ImGui::Render();
        }
        const ImGuiWindow* code = ImGui::FindWindowByName("Code Editor###code");
        ASSERT_NE(code, nullptr);
        EXPECT_TRUE(code->DockTabIsVisible);
        const ImGuiWindow* content = ImGui::FindWindowByName("Content Browser###content");
        ASSERT_NE(content, nullptr);
        EXPECT_TRUE(content->DockTabIsVisible) << "in front of the Uploads panel in the same dock";
        EXPECT_FALSE(shell.WantsContinuousRedraw()); // the focus requests are done
    }
    panels.Clear();
    context.SetViewport(nullptr);
    context.SetGpuLoad(nullptr);
    context.SetAnimation(nullptr);
    ImGui_ImplNullRender_Shutdown();
    ImGui_ImplNullPlatform_Shutdown();
    ImGui::DestroyContext();
}

} // namespace
} // namespace vt::editor

namespace vt::editor {
namespace {

// The editor UI driven headlessly with simulated mouse input.
struct HeadlessUi {
    explicit HeadlessUi(EditorContext& context) : log(std::make_shared<LogBuffer>()) {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.ConfigWindowsMoveFromTitleBarOnly = true;
        ImGui_ImplNullPlatform_Init();
        ImGui_ImplNullRender_Init();
        io.DisplaySize = ImVec2(1600, 900);
        EditorTheme::Apply(1.0f);
        EditorTheme::LoadFonts(VT_EDITOR_FONT_DIR, 1.0f);
        context.SetViewport(&viewport);
        RegisterBuiltinPanels(panels, log);
        shell = std::make_unique<EditorShell>(context, panels);
        shell->LoadLayout();
        ctx = &context;
    }
    ~HeadlessUi() {
        shell.reset();
        panels.Clear();
        ctx->SetViewport(nullptr);
        ImGui_ImplNullRender_Shutdown();
        ImGui_ImplNullPlatform_Shutdown();
        ImGui::DestroyContext();
    }
    void Frame(int count = 1) {
        for (int i = 0; i < count; ++i) {
            ImGui_ImplNullRender_NewFrame();
            ImGui_ImplNullPlatform_NewFrame();
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            ImGui::NewFrame();
            shell->Draw();
            ImGui::Render();
        }
    }
    void MouseTo(glm::vec2 p) {
        ImGui::GetIO().AddMousePosEvent(p.x, p.y);
        Frame();
    }
    void Button(int button, bool down) {
        ImGui::GetIO().AddMouseButtonEvent(button, down);
        Frame();
    }
    void Key(ImGuiKey key, bool down) {
        ImGui::GetIO().AddKeyEvent(key, down);
        Frame();
    }
    // Screen position of a world point in the viewport image.
    glm::vec2 Project(glm::vec3 world) const {
        const glm::vec2 size(static_cast<f32>(viewport.w), static_cast<f32>(viewport.h));
        const glm::vec4 clip = ctx->Camera().Projection(size.x / size.y) * ctx->Camera().View() * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return origin + glm::vec2((ndc.x * 0.5f + 0.5f) * size.x, (0.5f - ndc.y * 0.5f) * size.y);
    }

    std::shared_ptr<LogBuffer> log;
    FakeViewport viewport;
    PanelRegistry panels;
    std::unique_ptr<EditorShell> shell;
    EditorContext* ctx = nullptr;
    glm::vec2 origin{0.0f};
};

TEST_F(EditorFixture, GizmoDragMovesTheSelection) {
    HeadlessUi ui(context);
    const Entity sun = Find("Sun");
    context.GetSelection().Set(sun);
    context.SetTool(GizmoTool::Move);
    ui.Frame(4);
    const ImGuiWindow* window = ImGui::FindWindowByName("Viewport###viewport");
    ASSERT_NE(window, nullptr);
    ui.origin = glm::vec2(window->InnerRect.Min.x, window->InnerRect.Min.y);
    ASSERT_GT(ui.viewport.w, 100u);

    // Walk along the screen projection of the x axis until the gizmo reports the x handle as hovered.
    const glm::vec3 start = world.GetConst<LocalTransform>(sun)->position;
    const glm::vec2 center = ui.Project(start);
    const glm::vec2 axis = glm::normalize(ui.Project(start + glm::vec3(1, 0, 0)) - center);
    glm::vec2 handle(-1.0f);
    for (f32 d = 10.0f; d < 300.0f; d += 4.0f) {
        ui.MouseTo(center + axis * d);
        if (ImGuizmo::IsOver(ImGuizmo::TRANSLATE_X)) {
            handle = center + axis * d;
            break;
        }
    }
    ASSERT_GE(handle.x, 0.0f) << "the x handle was never hovered";
    ui.Button(0, true);
    for (int i = 1; i <= 10; ++i) {
        ui.MouseTo(handle + axis * (8.0f * static_cast<f32>(i)));
    }
    EXPECT_TRUE(ImGuizmo::IsUsing());
    ui.Button(0, false);
    const glm::vec3 moved = world.GetConst<LocalTransform>(sun)->position;
    EXPECT_GT(moved.x - start.x, 0.2f);
    EXPECT_NEAR(moved.y, start.y, 1e-3f);
    EXPECT_NEAR(moved.z, start.z, 1e-3f);
    EXPECT_EQ(ui.viewport.picks, 0u) << "a gizmo drag must not pick";
    // One undo step restores it.
    context.UndoLast();
    EXPECT_NEAR(world.GetConst<LocalTransform>(sun)->position.x, start.x, 1e-4f);
}

TEST_F(EditorFixture, KeyboardMovesTheCameraInTheSelectedSpace) {
    HeadlessUi ui(context);
    ui.Frame(4);
    const ImGuiWindow* window = ImGui::FindWindowByName("Viewport###viewport");
    ASSERT_NE(window, nullptr);
    const glm::vec2 middle((window->InnerRect.Min.x + window->InnerRect.Max.x) * 0.5f,
                           (window->InnerRect.Min.y + window->InnerRect.Max.y) * 0.5f);
    ui.MouseTo(middle);

    // World: W moves along the ground (the camera looks down, the height stays).
    context.SetSpace(GizmoSpace::World);
    glm::vec3 before = context.Camera().Position();
    ui.Key(ImGuiKey_W, true);
    ui.Frame(10);
    ui.Key(ImGuiKey_W, false);
    glm::vec3 after = context.Camera().Position();
    EXPECT_LT(after.z, before.z - 0.1f);
    EXPECT_NEAR(after.y, before.y, 1e-4f);

    // Local: W moves along the view direction, which points down.
    context.SetSpace(GizmoSpace::Local);
    before = after;
    ui.Key(ImGuiKey_W, true);
    ui.Frame(10);
    ui.Key(ImGuiKey_W, false);
    after = context.Camera().Position();
    EXPECT_LT(after.y, before.y - 0.05f);

    // E: up (world +Y in world space).
    context.SetSpace(GizmoSpace::World);
    before = after;
    ui.Key(ImGuiKey_E, true);
    ui.Frame(5);
    ui.Key(ImGuiKey_E, false);
    EXPECT_GT(context.Camera().Position().y, before.y + 0.05f);

    // Tools moved to 1-4.
    ui.Key(ImGuiKey_3, true);
    ui.Key(ImGuiKey_3, false);
    EXPECT_EQ(context.Tool(), GizmoTool::Rotate);
    ui.Key(ImGuiKey_1, true);
    ui.Key(ImGuiKey_1, false);
    EXPECT_EQ(context.Tool(), GizmoTool::Select);

    // Shift + wheel changes the speed instead of dollying (also as a horizontal wheel, as browsers send it).
    const f32 speed = context.Camera().Speed();
    before = context.Camera().Position();
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
    ImGui::GetIO().AddMouseWheelEvent(0.0f, 1.0f);
    ui.Frame(2);
    EXPECT_GT(context.Camera().Speed(), speed);
    ImGui::GetIO().AddMouseWheelEvent(-2.0f, 0.0f);
    ui.Frame(2);
    EXPECT_LT(context.Camera().Speed(), speed);
    EXPECT_NEAR(glm::length(context.Camera().Position() - before), 0.0f, 1e-5f);

    // Shift + right drag pans: the position moves, the view direction stays.
    const glm::vec3 forward = context.Camera().Forward();
    ui.Button(1, true);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
    for (int i = 1; i <= 5; ++i) {
        ui.MouseTo(middle + glm::vec2(10.0f * static_cast<f32>(i), 0.0f));
    }
    ui.Button(1, false);
    EXPECT_GT(glm::length(context.Camera().Position() - before), 0.05f);
    EXPECT_GT(glm::dot(context.Camera().Forward(), forward), 0.99999f);

    // A plain right drag turns the view.
    ui.MouseTo(middle);
    ui.Button(1, true);
    for (int i = 1; i <= 5; ++i) {
        ui.MouseTo(middle + glm::vec2(10.0f * static_cast<f32>(i), 0.0f));
    }
    ui.Button(1, false);
    EXPECT_LT(glm::dot(context.Camera().Forward(), forward), 0.999f);
}

// ---- Project session (bridge protocol) ----

struct RecordingHost final : IProjectHost {
    std::vector<JsonValue> sent;
    void Send(const JsonValue& request) override { sent.push_back(request); }
    std::string LastType() const { return sent.empty() ? std::string() : sent.back().Find("type")->AsString(); }
};

JsonValue ParseOrDie(const char* text) {
    JsonValue json;
    std::string error;
    EXPECT_TRUE(ParseJson(text, json, error)) << error;
    return json;
}

TEST(ProjectSession, SaveRoundTripAndOneSaveAtATime) {
    RecordingHost host;
    ProjectSession session(host, "Demo", 5);
    session.Save(SaveKind::Manual, "First");
    ASSERT_EQ(host.LastType(), "save");
    EXPECT_EQ(host.sent.back().Find("kind")->AsString(), "manual");
    EXPECT_EQ(host.sent.back().Find("label")->AsString(), "First");
    EXPECT_TRUE(session.Saving());
    session.Save(SaveKind::Autosave); // ignored while a save runs
    EXPECT_EQ(host.sent.size(), 1u);
    const ProjectEffects effects = session.Apply(ParseOrDie(R"({"type": "saved", "kind": "manual",
        "save": {"id": "a", "kind": "manual", "label": "First", "createdAt": "2026-12-28T10:00:00Z",
                 "createdText": "28/12 11:00", "sizeBytes": 2048}})"));
    EXPECT_TRUE(effects.saved);
    EXPECT_FALSE(session.Saving());
    EXPECT_EQ(session.LastSavedAt(), "28/12 11:00");
    ASSERT_EQ(session.Saves().size(), 1u);
    EXPECT_EQ(session.ManualCount(), 1u);
}

TEST(ProjectSession, SaveLimitOffersTheOldestVersion) {
    RecordingHost host;
    ProjectSession session(host, "Demo", 2);
    session.Apply(ParseOrDie(R"({"type": "saves", "manualLimit": 2, "saves": [
        {"id": "new", "kind": "manual", "createdAt": "2026-12-28T12:00:00Z"},
        {"id": "auto", "kind": "autosave", "createdAt": "2026-12-28T13:00:00Z"},
        {"id": "old", "kind": "manual", "createdAt": "2026-12-27T09:00:00Z"}]})"));
    session.Save(SaveKind::Manual, "Third");
    session.Apply(ParseOrDie(R"({"type": "save_failed", "kind": "manual", "code": "save_limit", "message": "limit"})"));
    EXPECT_TRUE(session.SaveLimitHit());
    EXPECT_FALSE(session.Saving());
    ASSERT_NE(session.OldestManual(), nullptr);
    EXPECT_EQ(session.OldestManual()->id, "old");
    session.Save(SaveKind::Manual, session.PendingLabel(), session.OldestManual()->id);
    EXPECT_EQ(host.sent.back().Find("replace")->AsString(), "old");
    EXPECT_EQ(host.sent.back().Find("label")->AsString(), "Third");
    // The answer removes the replaced save and adds the new one; the autosave slot stays single.
    session.Apply(ParseOrDie(R"({"type": "saved", "kind": "manual", "replaced": "old",
        "save": {"id": "third", "kind": "manual", "createdAt": "2026-12-28T14:00:00Z"}})"));
    EXPECT_EQ(session.ManualCount(), 2u);
    EXPECT_EQ(session.Saves().size(), 3u);
}

TEST(ProjectSession, EventsBecomeEffectsAndState) {
    RecordingHost host;
    ProjectSession session(host, "Demo", 5);
    ProjectEffects effects = session.Apply(ParseOrDie(R"({"type": "files_changed", "source": "workspace",
        "paths": ["assets/rock.obj", "shaders/a.wgsl"]})"));
    EXPECT_EQ(effects.changedFiles.size(), 2u);
    effects = session.Apply(ParseOrDie(R"({"type": "restored", "save": {"createdAt": "x"}})"));
    EXPECT_TRUE(effects.reloadProject);
    effects = session.Apply(ParseOrDie(R"({"type": "autosave_now"})"));
    EXPECT_TRUE(effects.autosaveNow);
    session.Apply(ParseOrDie(R"({"type": "upload", "name": "rock.obj", "loaded": 50, "total": 100, "state": "running"})"));
    session.Apply(ParseOrDie(R"({"type": "upload", "name": "rock.obj", "loaded": 100, "total": 100, "state": "done"})"));
    ASSERT_EQ(session.Uploads().size(), 1u);
    EXPECT_EQ(session.Uploads()[0].state, UploadEntry::State::Done);
    session.ClearFinishedUploads();
    EXPECT_TRUE(session.Uploads().empty());
    session.Apply(ParseOrDie(R"({"type": "workspace", "state": "conflict", "name": "game", "files": ["a.txt"]})"));
    EXPECT_EQ(session.Workspace(), WorkspaceState::Conflict);
    EXPECT_EQ(session.WorkspaceConflicts().size(), 1u);
    session.ResolveWorkspace(true);
    EXPECT_EQ(host.sent.back().Find("use")->AsString(), "folder");
    // Dirty is reported only on changes.
    session.SetDirty(true);
    session.SetDirty(true);
    session.SetDirty(false);
    usize dirtyMessages = 0;
    for (const JsonValue& request : host.sent) {
        dirtyMessages += request.Find("type")->AsString() == "dirty" ? 1 : 0;
    }
    EXPECT_EQ(dirtyMessages, 2u);
}

TEST(InputUsage, CountsNameLiteralsOutsideCommentsAndFindsActionCalls) {
    const InputUsage usage = ScanInputUsage({
        {"src/game.cpp", "// game.Action(\"Commented\")\n"
                         "static vt::Action g_jump;\n"
                         "VT_GAME_MODULE(game) {\n"
                         "    g_jump = game.Action( \"Jump\" );\n"
                         "    /* \"Block\" */ char q = '\"'; vt::Log(\"Jump\");\n"
                         "    auto x = MyAction(\"NotACall\");\n"
                         "}\n"},
        {"src/other.h", "inline const char* kName = \"Jump\";\n"},
    });
    const std::vector<CodePlace>& jump = usage.PlacesOf("Jump");
    ASSERT_EQ(jump.size(), 3u);
    EXPECT_EQ(jump[0], (CodePlace{"src/game.cpp", 4}));
    EXPECT_EQ(jump[1], (CodePlace{"src/game.cpp", 5}));
    EXPECT_EQ(jump[2], (CodePlace{"src/other.h", 1}));
    EXPECT_TRUE(usage.PlacesOf("Commented").empty());
    EXPECT_TRUE(usage.PlacesOf("Block").empty());
    ASSERT_EQ(usage.requested.size(), 1u); // MyAction(...) is not Action(...)
    EXPECT_EQ(usage.requested.begin()->first, "Jump");
    EXPECT_EQ(DescribePlaces(jump, 2), "src/game.cpp:4, src/game.cpp:5 and 1 more");
}

TEST(GameCodeController, WritesStarterCodeOnlyIntoProjectsWithoutSources) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("vt_starter_" + std::to_string(::testing::UnitTest::GetInstance()->random_seed()));
    fs::remove_all(root);
    fs::create_directories(root);
    EXPECT_NE(GameCodeController::StarterCode().find("VT_GAME_MODULE"), std::string_view::npos);
    EXPECT_EQ(GameCodeController::WriteStarterCode(root.string()), "src/game.cpp");
    EXPECT_TRUE(fs::exists(root / "src" / "game.cpp"));
    EXPECT_EQ(GameCodeController::WriteStarterCode(root.string()), ""); // already has game code
    // The starter input map holds the actions the starter code asks for.
    EXPECT_EQ(GameCodeController::WriteStarterInputMap(root.string()), "settings/input.vtinput");
    EXPECT_EQ(GameCodeController::WriteStarterInputMap(root.string()), ""); // kept
    JsonValue json;
    std::string error;
    ASSERT_TRUE(ParseJson(std::string(GameCodeController::StarterInputMap()), json, error)) << error;
    InputMap map;
    ASSERT_TRUE(LoadInputMap(json, map, error)) << error;
    const InputUsage usage = ScanProjectInputUsage(root.string());
    ASSERT_FALSE(usage.requested.empty());
    for (const auto& [name, places] : usage.requested) {
        EXPECT_NE(map.Find(name), nullptr) << name << " (asked for by the starter code)";
    }
    fs::remove_all(root);
}

// A stored module runs only on the engine it was built for; one without a stamp or with another engine's is
// built again, unless the project has no sources to build it from.
TEST(GameCodeController, RebuildsAModuleBuiltForAnotherEngine) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("vt_stamp_" + std::to_string(::testing::UnitTest::GetInstance()->random_seed()));
    fs::remove_all(root);
    fs::create_directories(root / "build");
    const auto write = [&](const char* path, const char* text) {
        std::FILE* file = std::fopen((root / path).string().c_str(), "wb");
        ASSERT_NE(file, nullptr);
        std::fputs(text, file);
        std::fclose(file);
    };
    const std::string r = root.string();
    EXPECT_EQ(GameCodeController::OutdatedModule(r, "0.8.9"), ""); // no module
    write("build/game.wasm", "\0asm");
    EXPECT_EQ(GameCodeController::OutdatedModule(r, "0.8.9"), ""); // no sources: an SDK-built module stays
    fs::create_directories(root / "src");
    write("src/game.cpp", "// game");
    EXPECT_EQ(GameCodeController::OutdatedModule(r, "0.8.9"), "none");
    write("build/game.engine", "0.8.8\n");
    EXPECT_EQ(GameCodeController::OutdatedModule(r, "0.8.9"), "0.8.8");
    write("build/game.engine", "0.8.9\n");
    EXPECT_EQ(GameCodeController::OutdatedModule(r, "0.8.9"), "");
    EXPECT_EQ(GameCodeController::OutdatedModule(r, ""), ""); // not in a project page
    fs::remove_all(root);
}

// The project import: "running" events block the editor (the UI shows a window) until "done" or "failed".
TEST(ProjectSession, ImportEventsTrackTheRunningImport) {
    RecordingHost host;
    ProjectSession session(host, "Demo", 5);
    EXPECT_FALSE(session.Importing());
    session.Apply(ParseOrDie(R"({"type": "import", "state": "running", "text": "Reading game-project.zip"})"));
    EXPECT_TRUE(session.Importing());
    EXPECT_EQ(session.ImportText(), "Reading game-project.zip");
    session.Apply(ParseOrDie(R"({"type": "import", "state": "running", "text": "Saving the imported project"})"));
    EXPECT_TRUE(session.Importing());
    session.Apply(ParseOrDie(R"({"type": "import", "state": "done", "text": ""})"));
    EXPECT_FALSE(session.Importing());
    session.Apply(ParseOrDie(R"({"type": "import", "state": "running", "text": "Reading broken.zip"})"));
    session.Apply(ParseOrDie(R"({"type": "import", "state": "failed", "text": "not a zip"})"));
    EXPECT_FALSE(session.Importing());
}

// Copying the Output Log: one line per message, warnings and errors keep their level.
TEST(OutputLog, LinesAsClipboardText) {
    const std::vector<LogBuffer::Line> lines = {{LogLevel::Info, "project: saved", 1},
                                                {LogLevel::Warning, "shader: slow path", 2},
                                                {LogLevel::Error, "game: stopped", 3}};
    EXPECT_EQ(LogLinesText(lines), "project: saved\nwarning: shader: slow path\nerror: game: stopped\n");
    EXPECT_EQ(LogLinesText({}), "");
}

// Auto-scroll follows new lines only at the end: after scrolling up, a steady stream of lines leaves the view.
TEST_F(EditorFixture, OutputLogAutoScrollOnlyAtTheEnd) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui_ImplNullPlatform_Init();
    ImGui_ImplNullRender_Init();
    ImGui::GetIO().DisplaySize = ImVec2(800, 600);
    ImGui::GetIO().IniFilename = nullptr; // no imgui.ini from tests
    EditorTheme::LoadFonts(VT_EDITOR_FONT_DIR, 1.0f);
    auto buffer = std::make_shared<LogBuffer>();
    OutputLogPanel panel(buffer);
    ImGuiWindow* lines = nullptr;
    auto draw = [&] {
        ImGui_ImplNullRender_NewFrame();
        ImGui_ImplNullPlatform_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowSize(ImVec2(400, 200));
        ImGui::Begin("log");
        panel.OnGui(context);
        ImGui::End();
        ImGui::Render();
        for (ImGuiWindow* window : GImGui->Windows) {
            if (std::string_view(window->Name).find("/lines") != std::string_view::npos) {
                lines = window;
            }
        }
    };
    for (int i = 0; i < 200; ++i) {
        buffer->Append(LogLevel::Info, "line " + std::to_string(i));
    }
    draw();
    draw();
    ASSERT_NE(lines, nullptr);
    EXPECT_GT(lines->ScrollMax.y, 100.0f);
    EXPECT_NEAR(lines->Scroll.y, lines->ScrollMax.y, 1.0f); // followed to the end
    ImGui::SetScrollY(lines, 0.0f); // the wheel scrolled up
    draw();
    for (int i = 0; i < 5; ++i) {
        buffer->Append(LogLevel::Info, "more");
        draw();
    }
    EXPECT_LT(lines->Scroll.y, 1.0f); // stays where the user scrolled
    ImGui::SetScrollY(lines, lines->ScrollMax.y); // back at the end: follows again
    draw();
    buffer->Append(LogLevel::Info, "last");
    draw();
    draw();
    EXPECT_NEAR(lines->Scroll.y, lines->ScrollMax.y, 1.0f);
    ImGui_ImplNullRender_Shutdown();
    ImGui_ImplNullPlatform_Shutdown();
    ImGui::DestroyContext();
}

TEST(ProjectSession, BuildRequestsAndResults) {
    RecordingHost host;
    ProjectSession session(host, "P", 5);
    session.Build();
    EXPECT_EQ(host.LastType(), "build");
    EXPECT_TRUE(session.Building());
    EXPECT_FALSE(session.Apply(ParseOrDie(R"({"type":"build","state":"running"})")).buildFinished);
    EXPECT_EQ(session.BuildStatus(), BuildState::Running);
    const ProjectEffects failed = session.Apply(ParseOrDie(R"({"type":"build","state":"failed","message":"1 error",
        "log":"...","diagnostics":[{"file":"src/game.cpp","line":12,"column":5,"severity":"error","message":"expected ';'"}]})"));
    EXPECT_TRUE(failed.buildFinished);
    EXPECT_FALSE(session.Building());
    ASSERT_EQ(session.BuildDiagnostics().size(), 1u);
    EXPECT_EQ(session.BuildDiagnostics()[0].line, 12u);
    EXPECT_EQ(session.BuildDiagnostics()[0].file, "src/game.cpp");
}

TEST_F(EditorFixture, GameCodeControllerDebouncesBuildsAndKeepsUnknownComponents) {
    GameCodeController game(context, catalog);
    game.OnFilesChanged("/nowhere", {"assets/rock.obj", "scenes/main.vtscene"}, 10.0);
    EXPECT_FALSE(game.TakeBuildRequest(20.0)); // no source changed
    game.OnFilesChanged("/nowhere", {"src/game.cpp"}, 10.0);
    EXPECT_FALSE(game.TakeBuildRequest(10.2)); // debounced
    game.OnFilesChanged("/nowhere", {"src/player.h"}, 10.5);
    EXPECT_FALSE(game.TakeBuildRequest(11.0));
    EXPECT_TRUE(game.TakeBuildRequest(11.4));
    EXPECT_FALSE(game.TakeBuildRequest(12.0)); // once
    game.SetAutoBuild(false);
    game.OnFilesChanged("/nowhere", {"src/game.cpp"}, 20.0);
    EXPECT_FALSE(game.TakeBuildRequest(30.0));

    // Unknown component types stay pending (saved back by SaveScene) until a module registers them.
    const Entity planet = Find("Planet 1");
    JsonValue component = JsonValue::MakeObject();
    component.Set("type", "game::Orbit");
    game.SetPendingComponents({PendingComponent{planet, "game::Orbit", component, nullptr}});
    EXPECT_EQ(game.PendingComponents().size(), 1u);
    EXPECT_FALSE(game.LoadFromProject("/nowhere")); // no module file
    // Play and Stop without a module are harmless.
    context.Play();
    game.Tick(0.016f);
    context.Stop();
    game.Tick(0.016f);
    EXPECT_FALSE(game.Loaded());
}

} // namespace
} // namespace vt::editor

TEST(InterfaceScale, FollowsTheScreenUntilSetByHandAndPersists) {
    using vt::editor::InterfaceScale;
    EXPECT_FLOAT_EQ(InterfaceScale::AutomaticFor(0, 0), 1.0f);
    EXPECT_FLOAT_EQ(InterfaceScale::AutomaticFor(1366, 768), 1.0f);
    EXPECT_FLOAT_EQ(InterfaceScale::AutomaticFor(1920, 1080), 1.15f);
    EXPECT_FLOAT_EQ(InterfaceScale::AutomaticFor(2560, 1440), 1.3f);
    EXPECT_FLOAT_EQ(InterfaceScale::AutomaticFor(3840, 2160), 1.5f);

    vt::platform::SaveSetting(InterfaceScale::kSettingKey, "auto");
    InterfaceScale scale;
    scale.Load();
    scale.SetScreen(1920, 1080); // the platform's screen differs (headless, Node.js, browser)
    EXPECT_TRUE(scale.Automatic());
    EXPECT_FLOAT_EQ(scale.Value(), 1.15f);

    scale.StepBy(InterfaceScale::kStep);
    EXPECT_FALSE(scale.Automatic());
    EXPECT_FLOAT_EQ(scale.Value(), 1.25f);
    scale.SetManual(9.0f);
    EXPECT_FLOAT_EQ(scale.Value(), InterfaceScale::kMax);
    scale.SetManual(1.234f);
    EXPECT_FLOAT_EQ(scale.Value(), 1.23f);
#if !VT_PLATFORM_WEB // the web tests run under Node.js, without localStorage
    EXPECT_EQ(vt::platform::LoadSetting(InterfaceScale::kSettingKey).value_or(""), "123");

    InterfaceScale reloaded;
    reloaded.Load();
    EXPECT_FLOAT_EQ(reloaded.Value(), 1.23f);
    reloaded.SetAutomatic();
    EXPECT_EQ(vt::platform::LoadSetting(InterfaceScale::kSettingKey).value_or(""), "auto");
#endif
}

namespace vt::editor {
namespace {

// Stands in for GpuGeometry: hands out mesh ids for the surfaces it has seen.
class FakeSurfaceMeshes final : public ISurfaceMeshes {
public:
    void SyncGeometry(const GeometryLibrary& library) override {
        std::erase_if(meshes, [&](const auto& entry) { return library.Surface(entry.first) == nullptr; });
        for (const u32 id : library.SurfaceIds()) {
            if (!meshes.contains(id)) {
                meshes[id] = next++;
            }
        }
    }
    std::optional<u32> SurfaceMesh(u32 surface) const override {
        const auto it = meshes.find(surface);
        return it == meshes.end() ? std::nullopt : std::optional<u32>(it->second);
    }
    std::map<u32, u32> meshes;
    u32 next = 500;
};

struct GeometryFixture : EditorFixture {
    GeometryFixture() : geometry(library, catalog, meshes) {
        registry.Register<CurveRenderer>();
        context.SetGeometry(&geometry);
    }
    ~GeometryFixture() override { context.SetGeometry(nullptr); }

    GeometryLibrary library;
    FakeSurfaceMeshes meshes;
    GeometryEditor geometry;
};

// The file manager's operations on both stores (the demo's memory store and the working copy on disk).
void CheckFileOperations(ProjectFiles& files) {
    FileChangeSet changes;
    std::string error;
    files.Store().Write("src/game.cpp", "int main;", error);
    files.Store().Write("assets/a.txt", "a", error);

    const auto folder = files.NewFolder("", changes, error);
    ASSERT_TRUE(folder) << error;
    EXPECT_EQ(*folder, "New folder");
    EXPECT_EQ(changes.written, std::vector<std::string>{"New folder/.vtkeep"});
    EXPECT_TRUE(files.Store().IsFolder("New folder"));
    EXPECT_EQ(*files.NewFolder("", changes, error), "New folder 2");

    changes = {};
    const auto renamed = files.Rename("New folder", "levels", changes, error);
    ASSERT_TRUE(renamed) << error;
    EXPECT_EQ(*renamed, "levels");
    EXPECT_TRUE(files.Store().Exists("levels/.vtkeep"));
    EXPECT_FALSE(files.Store().Exists("New folder"));
    EXPECT_FALSE(files.Rename("levels", "a/b", changes, error)) << "slashes are refused";
    EXPECT_FALSE(files.Rename("levels", ".hidden", changes, error));
    EXPECT_FALSE(files.Rename("levels", "New folder 2", changes, error)) << "the name exists";

    changes = {};
    const auto moved = files.MoveInto("assets/a.txt", "levels", changes, error);
    ASSERT_TRUE(moved) << error;
    EXPECT_EQ(*moved, "levels/a.txt");
    EXPECT_EQ(files.Store().Read("levels/a.txt"), std::optional<std::string>("a"));
    EXPECT_NE(std::find(changes.removed.begin(), changes.removed.end(), "assets/a.txt"), changes.removed.end());
    EXPECT_NE(std::find(changes.written.begin(), changes.written.end(), "levels/a.txt"), changes.written.end());
    EXPECT_FALSE(files.MoveInto("levels", "levels", changes, error)) << "not into itself";

    changes = {};
    EXPECT_EQ(*files.CopyInto("levels/a.txt", "levels", changes, error), "levels/a copy.txt");
    EXPECT_EQ(*files.CopyInto("levels/a.txt", "levels", changes, error), "levels/a copy 2.txt");
    const auto folderCopy = files.CopyInto("levels", "", changes, error);
    ASSERT_TRUE(folderCopy) << error;
    EXPECT_EQ(*folderCopy, "levels copy");
    EXPECT_EQ(files.Store().Read("levels copy/a.txt"), std::optional<std::string>("a"));

    const std::vector<FileNode> root = files.Children("");
    ASSERT_GE(root.size(), 4u);
    EXPECT_TRUE(root.front().folder) << "folders first";
    for (const FileNode& node : files.Store().List()) {
        EXPECT_EQ(node.path.find(".vtkeep"), std::string::npos) << "keep files are not listed";
    }

    changes = {};
    ASSERT_TRUE(files.Delete("levels copy", changes, error)) << error;
    EXPECT_FALSE(files.Store().Exists("levels copy"));
    EXPECT_NE(std::find(changes.removed.begin(), changes.removed.end(), "levels copy/a.txt"), changes.removed.end());
    EXPECT_NE(std::find(changes.removed.begin(), changes.removed.end(), "levels copy"), changes.removed.end());
    EXPECT_TRUE(files.Store().Exists("levels/a.txt")) << "the original stays";
}

TEST(ProjectFiles, OperationsInMemory) {
    ProjectFiles files(std::make_unique<MemoryFileStore>());
    CheckFileOperations(files);
}

TEST(SampleGame, CopiesTheSampleAndRemovesTheProjectsOwnCode) {
    namespace fs = std::filesystem;
    const fs::path base = fs::temp_directory_path() / "vt_demo_project_test";
    fs::remove_all(base);
    const fs::path demo = base / "demo";
    const fs::path project = base / "project";
    auto write = [](const fs::path& path, const char* text) {
        fs::create_directories(path.parent_path());
        std::ofstream(path) << text;
    };
    write(demo / "src/game.cpp", "// demo");
    write(demo / "src/player.cpp", "// demo player");
    write(demo / "scenes/main.vtscene", "{}");
    write(demo / "assets/shapes/bricks.png", "png");
    write(project / "src/game.cpp", "// mine");
    write(project / "src/extra/helper.cpp", "// mine too");
    write(project / "assets/rock.obj", "o Rock");

    const DemoCopyResult result = CopyDemoProject(demo.string(), project.string());
    EXPECT_TRUE(result.error.empty()) << result.error;
    EXPECT_EQ(result.written, (std::vector<std::string>{"assets/shapes/bricks.png", "scenes/main.vtscene", "src/game.cpp",
                                                        "src/player.cpp"}));
    EXPECT_EQ(result.removed, (std::vector<std::string>{"src/extra/helper.cpp"}));
    std::ifstream game(project / "src/game.cpp");
    std::string text((std::istreambuf_iterator<char>(game)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "// demo");
    EXPECT_TRUE(fs::exists(project / "assets/rock.obj")); // other assets stay
    EXPECT_FALSE(CopyDemoProject((base / "missing").string(), project.string()).error.empty());
    fs::remove_all(base);
}

// The GPU test variants change the real Spire files: each leaves out its feature and names itself in the HUD.
TEST(SampleGame, SpireVariantsLeaveOutTheirFeature) {
    namespace fs = std::filesystem;
    const fs::path base = fs::temp_directory_path() / "vt_spire_variant_test";
    const auto read = [](const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    const auto count = [](const std::string& text, std::string_view what) {
        size_t n = 0;
        for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
            ++n;
        }
        return n;
    };
    if (!fs::is_directory(VT_SPIRE_DIR)) {
        GTEST_SKIP() << "the source tree is not visible from here (the WebAssembly tests)";
    }
    const std::string original = read(fs::path(VT_SPIRE_DIR) / "scenes/main.vtscene");
    ASSERT_GT(count(original, "\"vt::ParticleEmitter\""), 0u);
    ASSERT_GT(count(read(fs::path(VT_SPIRE_DIR) / "assets/shapes/Spire.mtl"), "disp "), 0u);
    EXPECT_EQ(FindSpireVariant(SpireVariant::Full), nullptr);
    for (const SpireVariantInfo& info : SpireTestVariants()) {
        fs::remove_all(base);
        fs::create_directories(base);
        ASSERT_TRUE(CopyDemoProject(VT_SPIRE_DIR, base.string()).error.empty());
        std::vector<std::string> written;
        ASSERT_EQ(ApplySpireVariant(info.variant, base.string(), written), "") << info.name;
        const std::string scene = read(base / "scenes/main.vtscene");
        JsonValue json;
        std::string error;
        ASSERT_TRUE(ParseJson(scene, json, error)) << error;
        EXPECT_NE(scene.find(std::string("GPU test: ") + info.name), std::string::npos) << info.name;
        {
            ComponentRegistry registry; // the engine loads the rewritten scene: one entity more (the label)
            RegisterSceneComponents(registry);
            RegisterPhysicsComponents(registry);
            RegisterUiComponents(registry);
            RegisterAnimationComponents(registry);
            World world(registry);
            AssetCatalog catalog;
            const SceneLoadResult loaded = LoadScene(world, json, catalog);
            EXPECT_TRUE(loaded.ok) << loaded.error;
            JsonValue before;
            ASSERT_TRUE(ParseJson(original, before, error));
            EXPECT_EQ(loaded.entities.size(), before.Find("entities")->AsArray().size() + 1);
        }
        const bool minimal = info.variant == SpireVariant::Minimal;
        const size_t emitters = count(scene, "\"vt::ParticleEmitter\"");
        const size_t templates = count(scene, "\"spire::Template\"");
        const bool relief = count(read(base / "assets/shapes/Spire.mtl"), "disp ") > 0;
        EXPECT_EQ(emitters == 0, info.variant == SpireVariant::NoParticles || minimal) << info.name;
        EXPECT_EQ(templates == 0, info.variant == SpireVariant::NoEffects || minimal) << info.name;
        EXPECT_EQ(!relief, info.variant == SpireVariant::NoRelief || minimal) << info.name;
        bool shadows = false;
        for (const JsonValue& entity : json.Find("entities")->AsArray()) {
            for (const JsonValue& component : entity.Find("components")->AsArray()) {
                if (component.Find("type")->AsString() == "vt::Light") {
                    shadows |= component.Find("fields")->Find("castShadows")->AsBool();
                }
            }
        }
        EXPECT_EQ(!shadows, minimal) << info.name;
        if (info.variant == SpireVariant::NoGameLights) {
            // No template that the game copies has a light; the level keeps its own.
            for (const JsonValue& entity : json.Find("entities")->AsArray()) {
                bool isTemplate = false;
                bool hasLight = false;
                for (const JsonValue& component : entity.Find("components")->AsArray()) {
                    isTemplate |= component.Find("type")->AsString() == "spire::Template";
                    hasLight |= component.Find("type")->AsString() == "vt::Light";
                }
                EXPECT_FALSE(isTemplate && hasLight);
            }
            EXPECT_GT(count(scene, "\"vt::Light\""), 10u);
        }
    }
    fs::remove_all(base);
}

TEST(ProjectFiles, OperationsOnDisk) {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "vt_project_files_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    {
        ProjectFiles files(MakeDiskFileStore(root.string()));
        CheckFileOperations(files);
    }
    std::filesystem::remove_all(root);
}

TEST_F(EditorFixture, DemoFilesAreTheSampleProjectAndAProjectUsesTheDisk) {
    EXPECT_TRUE(context.Files().Store().Exists("src/game.cpp"));
    FileChangeSet seen;
    context.SetFileChangeHandler([&](const FileChangeSet& changes) { seen = changes; });
    FileChangeSet changes;
    std::string error;
    ASSERT_TRUE(context.Files().Delete("README.md", changes, error));
    const u64 revision = context.ProjectFilesRevision();
    context.FilesChanged(changes);
    EXPECT_GT(context.ProjectFilesRevision(), revision);
    EXPECT_EQ(seen.removed, std::vector<std::string>{"README.md"});
    context.SetFileChangeHandler(nullptr);
}

TEST(EditorCamera, PanAndDollyFollowTheSpeed) {
    EditorCamera slow;
    EditorCamera fast;
    fast.AdjustSpeed(-4.0f); // faster
    ASSERT_GT(fast.SpeedScale(), 1.5f);
    const glm::vec3 start = slow.Position();
    slow.Pan({10.0f, 0.0f}, 600.0f);
    fast.Pan({10.0f, 0.0f}, 600.0f);
    EXPECT_NEAR(glm::length(fast.Position() - start) / glm::length(slow.Position() - start), fast.SpeedScale(), 1e-3f);
    EditorCamera slowDolly;
    EditorCamera fastDolly;
    fastDolly.AdjustSpeed(-4.0f);
    slowDolly.Dolly(1.0f);
    fastDolly.Dolly(1.0f);
    EXPECT_GT(glm::length(fastDolly.Position() - start), glm::length(slowDolly.Position() - start));
}

TEST_F(EditorFixture, FileManagerDrawsAndNavigatesHeadlessly) {
    HeadlessUi ui(context);
    FileManagerView view;
    auto frame = [&](bool all) {
        ImGui_ImplNullRender_NewFrame();
        ImGui_ImplNullPlatform_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowSize(ImVec2(900, 400));
        ImGui::Begin("Files test");
        if (all) {
            view.DrawAllFiles(context);
        } else {
            view.DrawFolders(context);
        }
        ImGui::End();
        ImGui::Render();
    };
    frame(false);
    EXPECT_GT(view.FileCount(), 5u);
    EXPECT_GE(view.FolderCount(), 4u);
    view.Navigate("assets/curves");
    frame(false);
    EXPECT_EQ(view.Folder(), "assets/curves");
    frame(true);
    // The folder goes away: the view falls back to the root.
    FileChangeSet changes;
    std::string error;
    ASSERT_TRUE(context.Files().Delete("assets", changes, error));
    context.FilesChanged(changes);
    frame(false);
    EXPECT_EQ(view.Folder(), "");
}

TEST_F(EditorFixture, NoSelectionInPlayOrPause) {
    HeadlessUi ui(context);
    ui.Frame(4);
    const ImGuiWindow* window = ImGui::FindWindowByName("Viewport###viewport");
    ASSERT_NE(window, nullptr);
    const glm::vec2 inside(window->InnerRect.Min.x + window->InnerRect.GetWidth() * 0.5f,
                           window->InnerRect.Min.y + window->InnerRect.GetHeight() * 0.7f);
    auto click = [&] {
        ui.MouseTo(inside);
        ui.Button(0, true);
        ui.Button(0, false);
    };
    context.GetSelection().Set(Find("Sun"));
    context.Play();
    EXPECT_TRUE(context.GetSelection().Empty()) << "Play clears the selection";
    click();
    EXPECT_EQ(ui.viewport.picks, 0u) << "no GPU pick while playing";
    context.CreateEmpty("Made in Play", kNullEntity);
    context.Tick(0.0f);
    EXPECT_TRUE(context.GetSelection().Empty()) << "nothing gets selected while playing";
    context.Pause();
    ui.Frame(2);
    click();
    EXPECT_EQ(ui.viewport.picks, 0u) << "no GPU pick while paused";
    context.Stop();
    EXPECT_TRUE(context.GetSelection().Empty()) << "Stop does not bring the old selection back";
    ui.Frame(2);
    click();
    EXPECT_EQ(ui.viewport.picks, 1u) << "picking works again after Stop";
}

TEST_F(EditorFixture, HidingIsUndoableAndCoversTheChildren) {
    const Entity parent = world.Create();
    world.Add(parent, LocalTransform{});
    const Entity child = world.Create();
    world.Add(child, LocalTransform{});
    world.Add(child, Parent{parent});
    context.SetHiddenInEditor(parent, true);
    EXPECT_TRUE(context.HiddenInEditor(parent));
    EXPECT_TRUE(context.HiddenInEditor(child));
    EXPECT_FALSE(context.HiddenInGame(child));
    context.UndoLast(); // one step for the whole subtree
    EXPECT_FALSE(context.HiddenInEditor(parent));
    EXPECT_FALSE(context.HiddenInEditor(child));
    EXPECT_FALSE(world.Has<Visibility>(child)) << "nothing hidden: no component";

    context.SetHiddenInGame(child, true);
    EXPECT_TRUE(context.HiddenInGame(child));
    EXPECT_FALSE(context.HiddenInGame(parent)) << "the game flag is per entity";
    context.SetHiddenInEditor(parent, true);
    context.SetHiddenInEditor(parent, false);
    EXPECT_TRUE(context.HiddenInGame(child)) << "showing in the editor keeps the game flag";
    context.SetHiddenInGame(child, false);
    EXPECT_FALSE(world.Has<Visibility>(child));
}

TEST_F(EditorFixture, OutlinerEyeHidesInTheEditor) {
    HeadlessUi ui(context);
    const Entity planet = Find("Planet 1");
    ASSERT_TRUE(world.IsAlive(planet));
    ui.Frame(4);
    context.SetHiddenInEditor(planet, true);
    ui.Frame(2); // draws the closed eye and the dimmed row without errors
    EXPECT_TRUE(context.HiddenInEditor(planet));
    context.Play();
    ui.Frame(2);
    EXPECT_EQ(context.Mode(), EditorMode::Play);
    context.Stop();
    EXPECT_TRUE(context.HiddenInEditor(planet)) << "Stop restores the edited scene, flags included";
}

TEST_F(EditorFixture, MaximizeAndFullScreen) {
    HeadlessUi ui(context);
    ui.Frame(4);
    EditorShell& shell = *ui.shell;
    shell.ToggleMaximized("viewport");
    ui.Frame(3);
    EXPECT_EQ(shell.MaximizedPanel(), "viewport");
    ImGuiWindow* maximized = ImGui::FindWindowByName("###maximized_viewport");
    ASSERT_NE(maximized, nullptr);
    EXPECT_TRUE(maximized->Active);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    EXPECT_FLOAT_EQ(maximized->Size.x, viewport->WorkSize.x);
    EXPECT_FLOAT_EQ(maximized->Size.y, viewport->WorkSize.y);
    // The event from a panel's button toggles it back.
    context.Events().Post(MaximizePanelEvent{"viewport"});
    ui.Frame(3);
    EXPECT_TRUE(shell.MaximizedPanel().empty());
    EXPECT_FALSE(ImGui::FindWindowByName("###maximized_viewport")->Active);
    // Another panel (opened on the way).
    context.Events().Post(MaximizePanelEvent{CodeEditorPanel::kId});
    ui.Frame(3);
    EXPECT_EQ(shell.MaximizedPanel(), CodeEditorPanel::kId);
    shell.ToggleMaximized(CodeEditorPanel::kId);
    ui.Frame(2);
    EXPECT_TRUE(shell.MaximizedPanel().empty());
    EXPECT_FALSE(shell.WantsContinuousRedraw());

    // The button on the Viewport's tab, between the title and the close button.
    ImGuiWindow* window = ImGui::FindWindowByName("###viewport");
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->DockIsActive);
    ImGuiTabBar* bar = window->DockNode->TabBar;
    ImGuiTabItem* tab = ImGui::TabBarFindTabByID(bar, window->TabId);
    ASSERT_NE(tab, nullptr);
    const ImVec2 pos = ImGui::TabBarGetTabPos(bar, tab);
    const f32 size = ImGui::GetFontSize();
    const f32 closeX = pos.x + tab->Width - ImGui::GetStyle().FramePadding.x - size;
    const glm::vec2 button(closeX - 2.0f - size * 0.5f, (bar->BarRect.Min.y + bar->BarRect.Max.y) * 0.5f);
    ui.MouseTo(button);
    ui.Button(0, true);
    ui.Button(0, false);
    ui.Frame(2);
    EXPECT_EQ(shell.MaximizedPanel(), "viewport");
    // The same button on the maximized window's title bar restores it.
    ImGuiWindow* top = ImGui::FindWindowByName("###maximized_viewport");
    const ImRect title = top->TitleBarRect();
    const f32 topCloseX = title.Max.x - ImGui::GetStyle().FramePadding.x - size;
    ui.MouseTo(glm::vec2(topCloseX - 2.0f - size * 0.5f, title.GetCenter().y));
    ui.Button(0, true);
    ui.Button(0, false);
    ui.Frame(2);
    EXPECT_TRUE(shell.MaximizedPanel().empty());
    EXPECT_TRUE(window->Active) << "the docked panel is back";

#ifndef __EMSCRIPTEN__ // under Node.js there is no document to make full screen
    EXPECT_FALSE(platform::IsFullscreen());
    platform::SetFullscreen(true);
    ui.Frame(1); // the top bar shows the leave-full-screen icon
    EXPECT_TRUE(platform::IsFullscreen());
    platform::SetFullscreen(false);
#endif
}

TEST_F(GeometryFixture, CreatesCurvesAndSurfacesWithEntities) {
    const Entity curveEntity = context.CreateCurve(CurvePreset::BSpline, kNullEntity, {1, 0, 0});
    ASSERT_TRUE(world.IsAlive(curveEntity));
    const CurveRenderer* renderer = world.GetConst<CurveRenderer>(curveEntity);
    ASSERT_NE(renderer, nullptr);
    ASSERT_NE(library.Curve(renderer->curve), nullptr);
    EXPECT_EQ(catalog.CurveName(renderer->curve), "Curve 1"); // no project: an in-memory name
    const std::optional<GeometryTarget> target = geometry.TargetOf(world, curveEntity);
    ASSERT_TRUE(target);
    EXPECT_EQ(target->kind, GeometryKind::Curve);
    EXPECT_FALSE(geometry.IsProjectAsset(*target));

    const Entity surfaceEntity = context.CreateSurface(SurfacePreset::Hill, kNullEntity);
    ASSERT_TRUE(world.IsAlive(surfaceEntity));
    const MeshRenderer* mesh = world.GetConst<MeshRenderer>(surfaceEntity);
    ASSERT_NE(mesh, nullptr);
    EXPECT_GE(mesh->mesh, 500u);
    const std::optional<GeometryTarget> surface = geometry.TargetOf(world, surfaceEntity);
    ASSERT_TRUE(surface);
    EXPECT_EQ(surface->kind, GeometryKind::Surface);
    EXPECT_FALSE(geometry.TargetOf(world, Find("Planet 1"))); // an ordinary mesh
    // Undo removes the entity (the asset stays, unreferenced).
    context.UndoLast();
    EXPECT_FALSE(world.IsAlive(surfaceEntity));
}

TEST_F(GeometryFixture, PointDragsMergeIntoOneUndoStep) {
    const Entity entity = context.CreateCurve(CurvePreset::Bezier, kNullEntity);
    const u32 curve = world.GetConst<CurveRenderer>(entity)->curve;
    const glm::dvec4 start = library.Curve(curve)->data.points[1];
    const usize before = context.Undo().Size();
    for (int i = 0; i < 5; ++i) {
        CurveData data = library.Curve(curve)->data;
        std::string error;
        const u32 indices[] = {1};
        ASSERT_TRUE(MovePoints(data, indices, {0.1, 0, 0}, error)) << error;
        context.Execute(geometry.MakeCurveEdit(curve, std::move(data), "Move points", true));
    }
    context.EndContinuousEdit();
    EXPECT_EQ(context.Undo().Size(), before + 1);
    EXPECT_NEAR(library.Curve(curve)->data.points[1].x, start.x + 0.5, 1e-9);
    context.UndoLast();
    EXPECT_NEAR(library.Curve(curve)->data.points[1].x, start.x, 1e-9);
    context.RedoLast();
    EXPECT_NEAR(library.Curve(curve)->data.points[1].x, start.x + 0.5, 1e-9);
}

TEST_F(GeometryFixture, DetailsShowEveryParametrization) {
    // The Details panel draws the spacing rows of each method, the domain and the parameter list (curve and
    // surface) without errors; a spacing change is one undo step.
    const Entity entity = context.CreateCurve(CurvePreset::BSpline, kNullEntity, {0, 0, 0});
    const u32 curve = world.GetConst<CurveRenderer>(entity)->curve;
    context.GetSelection().Set(entity);
    HeadlessUi ui(context);
    ui.Frame(3);
    std::string error;
    CurveData data = library.Curve(curve)->data;
    ASSERT_TRUE(MakeInterpolating(data, Parametrization::Centripetal, error)) << error;
    context.Execute(geometry.MakeCurveEdit(curve, data, "Interpolate", false));
    for (u32 m = 0; m < kParametrizationCount; ++m) {
        CurveData next = library.Curve(curve)->data;
        ASSERT_TRUE(SetParametrization(next, static_cast<Parametrization>(m), error)) << error;
        context.Execute(geometry.MakeCurveEdit(curve, next, "Change spacing", false));
        ui.Frame(2);
        EXPECT_EQ(library.Curve(curve)->data.interpolated->spacing.method, static_cast<Parametrization>(m));
    }
    CurveData mapped = library.Curve(curve)->data;
    ASSERT_TRUE(SetDomain(mapped, {1.0, 3.0}, error)) << error;
    context.Execute(geometry.MakeCurveEdit(curve, mapped, "Change domain", false));
    ui.Frame(2);
    EXPECT_NEAR(library.Curve(curve)->nurbs.end, 3.0, 1e-12);
    context.UndoLast();
    EXPECT_FALSE(library.Curve(curve)->data.domain);

    const Entity hill = context.CreateSurface(SurfacePreset::Hill, kNullEntity);
    const std::optional<GeometryTarget> target = geometry.TargetOf(world, hill);
    ASSERT_TRUE(target);
    const u32 surface = target->id;
    ASSERT_NE(surface, 0u);
    context.GetSelection().Set(hill);
    SurfaceData grid = library.Surface(surface)->data;
    ASSERT_TRUE(MakeInterpolating(grid, Parametrization::ChordLength, error)) << error;
    ASSERT_TRUE(SetParametrization(grid, 1, Parametrization::Manual, error)) << error;
    context.Execute(geometry.MakeSurfaceEdit(surface, grid, "Interpolate", false));
    ui.Frame(3);
    EXPECT_EQ(library.Surface(surface)->data.interpolated->spacing[1].method, Parametrization::Manual);
}

TEST_F(GeometryFixture, ViewportSelectsAndDragsControlPoints) {
    const Entity entity = context.CreateCurve(CurvePreset::Polyline, kNullEntity, context.Camera().Pivot());
    const u32 curve = world.GetConst<CurveRenderer>(entity)->curve;
    context.GetSelection().Set(entity);
    context.SetTool(GizmoTool::Move);
    HeadlessUi ui(context);
    ui.Frame(4);
    const ImGuiWindow* window = ImGui::FindWindowByName("Viewport###viewport");
    ASSERT_NE(window, nullptr);
    ui.origin = glm::vec2(window->InnerRect.Min.x, window->InnerRect.Min.y);

    // Click the third control point: it becomes the point selection (no GPU pick).
    const glm::vec3 local(library.Curve(curve)->data.points[2]);
    const glm::vec3 point = local + context.Camera().Pivot();
    ui.MouseTo(ui.Project(point));
    ui.Button(0, true);
    ui.Button(0, false);
    ASSERT_EQ(geometry.Points().indices.size(), 1u);
    EXPECT_EQ(geometry.Points().indices.front(), 2u);
    EXPECT_EQ(ui.viewport.picks, 0u);

    // The Move gizmo now sits on the point: drag its x handle.
    const glm::vec2 center = ui.Project(point);
    const glm::vec2 axis = glm::normalize(ui.Project(point + glm::vec3(1, 0, 0)) - center);
    glm::vec2 handle(-1.0f);
    for (f32 d = 10.0f; d < 300.0f; d += 4.0f) {
        ui.MouseTo(center + axis * d);
        if (ImGuizmo::IsOver(ImGuizmo::TRANSLATE_X)) {
            handle = center + axis * d;
            break;
        }
    }
    ASSERT_GE(handle.x, 0.0f) << "the x handle was never hovered";
    const usize before = context.Undo().Size();
    ui.Button(0, true);
    for (int i = 1; i <= 10; ++i) {
        ui.MouseTo(handle + axis * (8.0f * static_cast<f32>(i)));
    }
    ui.Button(0, false);
    const glm::dvec4 moved = library.Curve(curve)->data.points[2];
    EXPECT_GT(moved.x - static_cast<f64>(local.x), 0.2);
    EXPECT_NEAR(moved.z, static_cast<f64>(local.z), 1e-3);
    EXPECT_EQ(context.Undo().Size(), before + 1) << "one drag, one undo step";
    EXPECT_TRUE(Near(glm::vec3(world.GetConst<LocalTransform>(entity)->position), context.Camera().Pivot()))
        << "the entity itself stays";
    // The Details panel shows the curve with the selected point (drawn without errors).
    ui.Frame(2);
    context.UndoLast();
    EXPECT_NEAR(library.Curve(curve)->data.points[2].x, static_cast<f64>(local.x), 1e-6);
    // A click beside the points leaves point editing.
    ui.MouseTo(ui.origin + glm::vec2(0.15f * static_cast<f32>(ui.viewport.w), 0.6f * static_cast<f32>(ui.viewport.h)));
    ui.Button(0, true);
    ui.Button(0, false);
    EXPECT_TRUE(geometry.Points().indices.empty());
}

} // namespace
} // namespace vt::editor
