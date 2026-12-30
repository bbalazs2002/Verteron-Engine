#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include <glm/gtc/quaternion.hpp>

#include "animation/AnimationFile.h"
#include "animation/AnimationLibrary.h"
#include "animation/Animator.h"
#include "ecs/World.h"
#include "project/ProjectAnimations.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

AnimationTrack Track(std::string field, u32 width, std::vector<f32> times, std::vector<f32> values,
                     KeyInterpolation interpolation = KeyInterpolation::Linear, std::string target = {}) {
    AnimationTrack track;
    track.target = std::move(target);
    track.component = "vt::LocalTransform";
    track.field = std::move(field);
    track.width = width;
    track.interpolation = interpolation;
    track.times = std::move(times);
    track.values = std::move(values);
    return track;
}

// position.x goes 0 -> 10 over 2 seconds.
AnimationClip Slide() {
    AnimationClip clip;
    clip.duration = 2.0f;
    clip.tracks.push_back(Track("position", 3, {0.0f, 2.0f}, {0, 0, 0, 10, 0, 0}));
    return clip;
}

TEST(AnimationClip, SamplesStepLinearAndSmooth) {
    AnimationTrack track = Track("value", 1, {0.0f, 1.0f, 2.0f, 3.0f}, {0.0f, 1.0f, 1.0f, 0.0f});
    f32 out[4];
    SampleTrack(track, 0.5f, false, out);
    EXPECT_FLOAT_EQ(out[0], 0.5f);
    SampleTrack(track, -1.0f, false, out); // clamped to the first key
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    SampleTrack(track, 9.0f, false, out); // and the last
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    track.interpolation = KeyInterpolation::Step;
    SampleTrack(track, 2.9f, false, out);
    EXPECT_FLOAT_EQ(out[0], 1.0f);
    track.interpolation = KeyInterpolation::Smooth;
    SampleTrack(track, 1.0f, false, out); // passes through the keys
    EXPECT_FLOAT_EQ(out[0], 1.0f);
    SampleTrack(track, 1.5f, false, out); // the plateau overshoots a little (Catmull-Rom), symmetric
    EXPECT_GT(out[0], 1.0f);
    EXPECT_LT(out[0], 1.2f);
    f32 a[4];
    f32 b[4];
    SampleTrack(track, 1.25f, false, a);
    SampleTrack(track, 1.75f, false, b);
    EXPECT_NEAR(a[0], b[0], 1e-5f);
}

TEST(AnimationClip, RotationsTakeTheShortArc) {
    const glm::quat start = glm::angleAxis(glm::radians(10.0f), glm::vec3(0, 1, 0));
    const glm::quat end = -glm::angleAxis(glm::radians(30.0f), glm::vec3(0, 1, 0)); // same turn, other sign
    AnimationTrack track = Track("rotation", 4, {0.0f, 1.0f}, {start.x, start.y, start.z, start.w, end.x, end.y, end.z, end.w});
    for (const KeyInterpolation mode : {KeyInterpolation::Linear, KeyInterpolation::Smooth}) {
        track.interpolation = mode;
        f32 out[4];
        SampleTrack(track, 0.5f, true, out);
        const glm::quat q(out[3], out[0], out[1], out[2]);
        EXPECT_NEAR(glm::length(q), 1.0f, 1e-5f);
        EXPECT_NEAR(glm::degrees(glm::angle(q)), 20.0f, 0.1f); // halfway between 10 and 30 degrees
    }
}

TEST(AnimationClip, ValidatesTracks) {
    AnimationClip clip = Slide();
    EXPECT_EQ(ValidateClip(clip), "");
    clip.duration = 0.0f;
    EXPECT_NE(ValidateClip(clip), "");
    clip = Slide();
    clip.tracks[0].times = {1.0f, 1.0f};
    EXPECT_NE(ValidateClip(clip), "");
    clip = Slide();
    clip.tracks[0].values.pop_back();
    EXPECT_NE(ValidateClip(clip), "");
    clip = Slide();
    clip.tracks.push_back(clip.tracks[0]);
    EXPECT_NE(ValidateClip(clip), "");
}

TEST(AnimationClip, SetsAndRemovesKeys) {
    AnimationClip clip;
    const f32 one[3] = {1, 2, 3};
    const f32 two[3] = {4, 5, 6};
    ASSERT_TRUE(SetKey(clip, "", "vt::LocalTransform", "position", 3, false, 1.0f, one));
    ASSERT_TRUE(SetKey(clip, "", "vt::LocalTransform", "position", 3, false, 0.5f, two));
    ASSERT_TRUE(SetKey(clip, "", "vt::LocalTransform", "position", 3, false, 1.00001f, two)); // replaces the key at 1
    EXPECT_FALSE(SetKey(clip, "", "vt::LocalTransform", "position", 1, false, 2.0f, one));  // other width
    ASSERT_EQ(clip.tracks.size(), 1u);
    EXPECT_EQ(clip.tracks[0].times, (std::vector<f32>{0.5f, 1.0f}));
    EXPECT_EQ(clip.tracks[0].values, (std::vector<f32>{4, 5, 6, 4, 5, 6}));
    ASSERT_TRUE(SetKey(clip, "", "vt::LocalTransform", "position", 3, false, 3.0f, one));
    EXPECT_FLOAT_EQ(clip.duration, 3.0f); // grows to the last key
    EXPECT_EQ(ValidateClip(clip), "");
    EXPECT_FALSE(RemoveKey(clip, 0, 2.0f, 0.1f));
    EXPECT_TRUE(RemoveKey(clip, 0, 0.5f, 0.1f));
    EXPECT_TRUE(RemoveKey(clip, 0, 1.0f, 0.1f));
    EXPECT_TRUE(RemoveKey(clip, 0, 3.0f, 0.1f));
    EXPECT_TRUE(clip.tracks.empty()); // the last key took the track with it
}

TEST(AnimationFile, RoundTripsAndReportsErrors) {
    AnimationClip clip = Slide();
    clip.tracks.push_back(Track("rotation", 4, {0.0f, 0.1f}, {0, 0, 0, 1, 0, 0.0499792f, 0, 0.99875f},
                                KeyInterpolation::Smooth, "Arm/Hand"));
    const std::string text = WriteAnimationFile(clip);
    EXPECT_NE(text.find("0.1,"), std::string::npos) << text; // floats are written in their shortest form
    const AnimationFileResult read = ParseAnimationFile(text);
    ASSERT_TRUE(read.ok) << read.error;
    EXPECT_EQ(read.clip, clip);

    EXPECT_FALSE(ParseAnimationFile("{\"format\": \"verteron.curve\", \"version\": 1}").ok);
    EXPECT_FALSE(ParseAnimationFile("{\"format\": \"verteron.animation\", \"version\": 2, \"duration\": 1}").ok);
    const AnimationFileResult mixed = ParseAnimationFile(
        R"({"format": "verteron.animation", "version": 1, "duration": 1, "extra": 1,
            "tracks": [{"component": "vt::Light", "field": "intensity", "keys": [[0, 1], [1, 2, 3]]}]})");
    EXPECT_FALSE(mixed.ok);
    EXPECT_NE(mixed.error.find("same number"), std::string::npos) << mixed.error;
    const AnimationFileResult ok = ParseAnimationFile(
        R"({"format": "verteron.animation", "version": 1, "duration": 1, "extra": 1,
            "tracks": [{"component": "vt::Light", "field": "intensity", "interpolation": "step", "keys": [[0, 1]]}]})");
    ASSERT_TRUE(ok.ok) << ok.error;
    EXPECT_EQ(ok.warnings.size(), 1u);
    EXPECT_EQ(ok.clip.tracks[0].interpolation, KeyInterpolation::Step);
}

TEST(Animator, WrapsLoopsPingPongAndOnce) {
    EXPECT_FLOAT_EQ(ClipTime(2.5f, 2.0f, AnimationWrap::Loop), 0.5f);
    EXPECT_FLOAT_EQ(ClipTime(2.5f, 2.0f, AnimationWrap::PingPong), 1.5f);
    EXPECT_FLOAT_EQ(ClipTime(2.5f, 2.0f, AnimationWrap::Once), 2.0f);

    Animator animator;
    animator.wrap = static_cast<u32>(AnimationWrap::Once);
    AdvanceAnimator(animator, 2.0f, 1.5f);
    EXPECT_TRUE(animator.playing);
    AdvanceAnimator(animator, 2.0f, 1.0f);
    EXPECT_FALSE(animator.playing);
    EXPECT_FLOAT_EQ(animator.time, 2.0f);
    AdvanceAnimator(animator, 2.0f, 1.0f); // stopped: stays
    EXPECT_FLOAT_EQ(animator.time, 2.0f);

    animator = Animator{};
    animator.speed = -1.0f; // a looping clip plays backwards from the end
    AdvanceAnimator(animator, 2.0f, 0.5f);
    EXPECT_FLOAT_EQ(animator.time, 1.5f);
}

class AnimatorTest : public ::testing::Test {
protected:
    AnimatorTest() : world(registry) { RegisterSceneComponents(registry); }

    Entity Node(const char* name, Entity parent = kNullEntity) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{});
        world.Add(e, Name{name});
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        return e;
    }

    ComponentRegistry registry;
    World world;
    AnimationLibrary library;
};

TEST_F(AnimatorTest, MovesTheEntityAndNamedDescendants) {
    const Entity door = Node("Door");
    const Entity hinge = Node("Hinge", door);
    const Entity handle = Node("Handle", hinge);
    AnimationClip clip = Slide();
    clip.tracks.push_back(Track("scale", 3, {0.0f, 2.0f}, {1, 1, 1, 3, 3, 3}, KeyInterpolation::Linear, "Hinge/Handle"));
    clip.tracks.push_back(Track("scale", 3, {0.0f}, {5, 5, 5}, KeyInterpolation::Linear, "Hinge/Missing"));
    AnimationTrack light = Track("intensity", 1, {0.0f}, {7});
    light.component = "vt::Light"; // the entity has no Light: skipped
    clip.tracks.push_back(light);
    const u32 id = library.Add("assets/animations/Door.vtanim", clip);
    ASSERT_NE(id, 0u);
    Animator animator;
    animator.clip = id;
    world.Add(door, animator);

    EXPECT_EQ(FindDescendant(world, door, "Hinge/Handle"), handle);
    EXPECT_TRUE(FindDescendant(world, door, "Handle").IsNull());
    UpdateAnimators(world, library, 0.5f);
    EXPECT_NEAR(world.Get<LocalTransform>(door)->position.x, 2.5f, 1e-5f);
    EXPECT_NEAR(world.Get<LocalTransform>(handle)->scale.y, 1.5f, 1e-5f);
    EXPECT_EQ(world.Get<LocalTransform>(hinge)->scale, glm::vec3(1.0f));

    // Stopped: holds the pose at its time; game code seeks by setting it.
    world.Get<Animator>(door)->playing = false;
    world.Get<Animator>(door)->time = 1.0f;
    UpdateAnimators(world, library, 0.5f);
    EXPECT_NEAR(world.Get<LocalTransform>(door)->position.x, 5.0f, 1e-5f);

    // A clip that disappears leaves the entity alone.
    library.Remove(id);
    world.Get<LocalTransform>(door)->position.x = -1.0f;
    UpdateAnimators(world, library, 0.5f);
    EXPECT_FLOAT_EQ(world.Get<LocalTransform>(door)->position.x, -1.0f);
}

TEST_F(AnimatorTest, AnimatesIntegersAndBooleansByStep) {
    const Entity lamp = Node("Lamp");
    world.Add(lamp, Light{});
    AnimationClip clip;
    clip.duration = 2.0f;
    AnimationTrack type = Track("type", 1, {0.0f, 1.0f}, {0.0f, 2.0f}, KeyInterpolation::Step);
    type.component = "vt::Light";
    AnimationTrack shadows = Track("castShadows", 1, {0.0f, 1.0f}, {0.0f, 1.0f}, KeyInterpolation::Step);
    shadows.component = "vt::Light";
    clip.tracks = {type, shadows};
    EXPECT_EQ(ApplyClip(world, lamp, clip, 0.5f), 2u);
    EXPECT_EQ(world.Get<Light>(lamp)->type, 0u);
    EXPECT_FALSE(world.Get<Light>(lamp)->castShadows);
    ApplyClip(world, lamp, clip, 1.5f);
    EXPECT_EQ(world.Get<Light>(lamp)->type, 2u);
    EXPECT_TRUE(world.Get<Light>(lamp)->castShadows);
}

class ProjectAnimationsTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "vt_project_animations_test";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "assets" / "anim");
    }
    void TearDown() override { std::filesystem::remove_all(root); }
    void Write(const std::string& path, const std::string& text) { std::ofstream(root / path, std::ios::binary) << text; }

    std::filesystem::path root;
    AnimationLibrary library;
    AssetCatalog catalog;
};

TEST_F(ProjectAnimationsTest, LoadsCreatesWritesAndRemoves) {
    Write("assets/anim/Door.vtanim", WriteAnimationFile(Slide()));
    Write("assets/anim/Broken.vtanim", "{\"format\": \"verteron.animation\"}");
    ProjectAnimations project(library, catalog, root.string());
    const ProjectAnimationsResult loaded = project.LoadAll();
    EXPECT_EQ(loaded.loaded, std::vector<std::string>{"assets/anim/Door.vtanim"});
    EXPECT_EQ(loaded.failed, std::vector<std::string>{"assets/anim/Broken.vtanim"});
    const std::optional<u32> door = catalog.FindAsset(AssetKind::Animation, "assets/anim/Door.vtanim");
    ASSERT_TRUE(door);

    // Changed outside: read again in place (same id).
    AnimationClip longer = Slide();
    longer.duration = 4.0f;
    Write("assets/anim/Door.vtanim", WriteAnimationFile(longer));
    EXPECT_EQ(project.Update({"assets/anim/Door.vtanim", "assets/other.txt"}).loaded.size(), 1u);
    EXPECT_FLOAT_EQ(library.Get(*door)->clip.duration, 4.0f);

    // Created in memory, written on save.
    const std::string path = project.FreePath("assets/animations/Animation");
    EXPECT_EQ(path, "assets/animations/Animation 1.vtanim");
    const u32 created = project.Create(path, Slide());
    ASSERT_NE(created, 0u);
    EXPECT_TRUE(project.HasDirty());
    EXPECT_EQ(project.WriteDirty(), std::vector<std::string>{path});
    EXPECT_TRUE(std::filesystem::exists(root / path));
    EXPECT_FALSE(project.HasDirty());

    std::filesystem::remove(root / "assets/anim/Door.vtanim");
    EXPECT_EQ(project.Update({"assets/anim/Door.vtanim"}).removed.size(), 1u);
    EXPECT_FALSE(catalog.FindAsset(AssetKind::Animation, "assets/anim/Door.vtanim"));
    project.ReleaseAll();
    EXPECT_TRUE(library.Ids().empty());
}

} // namespace
} // namespace vt
