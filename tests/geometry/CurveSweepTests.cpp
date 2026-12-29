#include <gtest/gtest.h>

#include <cmath>
#include <map>

#include "ecs/ComponentRegistry.h"
#include "geometry/curves/CurveEditing.h"
#include "geometry/curves/CurveSweep.h"
#include "geometry/curves/Interpolation.h"
#include "scene/PathFollowing.h"
#include "scene/SceneComponents.h"
#include "scene/SweepSync.h"

namespace vt {
namespace {

// A closed, non-planar loop (a wavy ring): the frames must still join at the seam without a step.
CurveData WavyRing() {
    std::vector<glm::dvec3> points;
    for (int i = 0; i < 12; ++i) {
        const f64 a = 6.283185307179586 * i / 12.0;
        points.push_back({5.0 * std::cos(a), 1.5 * std::sin(3.0 * a), 4.0 * std::sin(a)});
    }
    CurveData curve;
    std::string error;
    EXPECT_TRUE(InterpolateCurve(points, 3, Parametrization::Centripetal, true, curve, error)) << error;
    return curve;
}

f64 AngleBetween(const CurveFrame& a, const CurveFrame& b) {
    // The normal of b against a's, both projected onto b's normal plane (the frames turn with the tangent).
    const glm::dvec3 n = glm::normalize(a.normal - b.tangent * glm::dot(a.normal, b.tangent));
    return std::acos(std::clamp(glm::dot(n, b.normal), -1.0, 1.0));
}

TEST(CurveSweep, FramesAreOrthonormalAndDoNotTwistOnAPlanarCurve) {
    const CurveData data = MakeCurvePreset(CurvePreset::BSpline); // in the xz plane
    const NurbsCurve curve = BuildNurbsCurve(data);
    const ArcLengthTable arc(curve);
    const std::vector<CurveFrame> frames = RotationMinimizingFrames(curve, arc, 64);
    ASSERT_EQ(frames.size(), 64u);
    EXPECT_NEAR(frames.front().distance, 0.0, 1e-12);
    EXPECT_NEAR(frames.back().distance, arc.Length(), 1e-9);
    for (const CurveFrame& f : frames) {
        EXPECT_NEAR(glm::length(f.tangent), 1.0, 1e-9);
        EXPECT_NEAR(glm::length(f.normal), 1.0, 1e-9);
        EXPECT_NEAR(glm::dot(f.tangent, f.normal), 0.0, 1e-9);
        EXPECT_NEAR(glm::length(f.binormal - glm::cross(f.tangent, f.normal)), 0.0, 1e-12);
        EXPECT_NEAR(f.normal.y, 1.0, 1e-6); // a planar curve keeps the plane normal: no twist
    }
}

TEST(CurveSweep, ClosedCurvesJoinWithoutAStep) {
    const CurveData data = WavyRing();
    const NurbsCurve curve = BuildNurbsCurve(data);
    ASSERT_TRUE(curve.periodic);
    const ArcLengthTable arc(curve);
    const std::vector<CurveFrame> frames = RotationMinimizingFrames(curve, arc, 200);
    ASSERT_EQ(frames.size(), 200u);
    f64 largest = 0.0;
    for (usize i = 0; i + 1 < frames.size(); ++i) {
        largest = std::max(largest, AngleBetween(frames[i], frames[i + 1]));
    }
    const f64 seam = AngleBetween(frames.back(), frames.front());
    EXPECT_LT(seam, 0.05);                // about the same small turn as anywhere else
    EXPECT_LT(seam, largest * 1.5 + 1e-3); // no step at the join
}

TEST(CurveSweep, MeshIsOutwardFacingAndClosedAtTheSeam) {
    const CurveData data = WavyRing();
    const NurbsCurve curve = BuildNurbsCurve(data);
    const ArcLengthTable arc(curve);
    SweepSettings settings;
    settings.width = 0.4;
    settings.height = 0.4;
    settings.segments = 10;
    settings.rings = 100;
    const SweepMesh mesh = BuildSweepMesh(curve, arc, settings);
    const u32 ring = settings.segments + 1;
    ASSERT_EQ(mesh.vertices.size(), (settings.rings + 1) * ring); // closed: a seam ring, no caps
    EXPECT_EQ(mesh.indices.size(), settings.rings * settings.segments * 6u);
    for (const u32 index : mesh.indices) {
        ASSERT_LT(index, mesh.vertices.size());
    }
    // The seam ring sits where the first one does.
    for (u32 j = 0; j < ring; ++j) {
        const PackedVertex& a = mesh.vertices[j];
        const PackedVertex& b = mesh.vertices[settings.rings * ring + j];
        for (int k = 0; k < 3; ++k) {
            EXPECT_NEAR(a.position[k], b.position[k], 1e-4f);
        }
    }
    // Every triangle faces away from the curve (its normal agrees with the vertex normals).
    for (usize t = 0; t < mesh.indices.size(); t += 3) {
        auto p = [&](usize i) {
            const PackedVertex& v = mesh.vertices[mesh.indices[t + i]];
            return glm::vec3(v.position[0], v.position[1], v.position[2]);
        };
        const PackedVertex& v0 = mesh.vertices[mesh.indices[t]];
        const glm::vec3 face = glm::cross(p(1) - p(0), p(2) - p(0));
        EXPECT_GT(glm::dot(face, glm::vec3(v0.normal[0], v0.normal[1], v0.normal[2])), 0.0f) << "triangle " << t / 3;
    }
    EXPECT_GT(mesh.bounds.radius, 4.0f);

    // An open curve with a rectangle: four hard-edged sides and two caps.
    const CurveData open = MakeCurvePreset(CurvePreset::BSpline);
    const NurbsCurve openCurve = BuildNurbsCurve(open);
    SweepSettings rect;
    rect.profile = SweepProfile::Rectangle;
    rect.rings = 20;
    const SweepMesh rail = BuildSweepMesh(openCurve, ArcLengthTable(openCurve), rect);
    EXPECT_EQ(rail.vertices.size(), 20u * 8u + 2u * 5u);
    EXPECT_EQ(rail.indices.size(), 19u * 4u * 6u + 2u * 4u * 3u);
}

TEST(PathFollowing, MovesAtConstantSpeedAndWraps) {
    EXPECT_DOUBLE_EQ(AdvanceDistance(9.0, 2.0, 10.0, true), 1.0);
    EXPECT_DOUBLE_EQ(AdvanceDistance(1.0, -2.0, 10.0, true), 9.0);
    EXPECT_DOUBLE_EQ(AdvanceDistance(9.0, 2.0, 10.0, false), 10.0);
    EXPECT_DOUBLE_EQ(AdvanceDistance(1.0, -2.0, 10.0, false), 0.0);

    ComponentRegistry registry;
    RegisterSceneComponents(registry);
    World world(registry);
    GeometryLibrary library;
    const u32 curve = library.AddCurve("ring", WavyRing());
    ASSERT_NE(curve, 0u);
    const Entity rider = world.Create();
    world.Add(rider, LocalTransform{});
    PathFollower follower;
    follower.curve = curve;
    follower.speed = 3.0f;
    world.Add(rider, follower);

    // Equal time steps cover equal distances along the curve (chords of small steps ~ arc lengths).
    std::vector<f64> steps;
    glm::vec3 last = world.GetConst<LocalTransform>(rider)->position;
    UpdatePathFollowers(world, library, 0.0f);
    last = world.GetConst<LocalTransform>(rider)->position;
    for (int i = 0; i < 200; ++i) {
        UpdatePathFollowers(world, library, 1.0f / 60.0f);
        const glm::vec3 now = world.GetConst<LocalTransform>(rider)->position;
        steps.push_back(static_cast<f64>(glm::distance(now, last)));
        last = now;
    }
    const f64 expected = 3.0 / 60.0;
    for (const f64 step : steps) {
        EXPECT_NEAR(step, expected, expected * 0.01);
    }
    // Oriented: -Z along the direction of travel.
    const LocalTransform& local = *world.GetConst<LocalTransform>(rider);
    const CurveAsset& asset = *library.Curve(curve);
    const CurveSample sample = EvaluateCurve(asset.nurbs, asset.arcLength.ParameterAt(asset.nurbs, static_cast<f64>(world.GetConst<PathFollower>(rider)->distance)), 1);
    const glm::vec3 forward = local.rotation * glm::vec3(0, 0, -1);
    EXPECT_GT(glm::dot(forward, glm::normalize(glm::vec3(sample.d1))), 0.999f);
    // Laps wrap around (a closed curve).
    UpdatePathFollowers(world, library, 1000.0f);
    EXPECT_LT(world.GetConst<PathFollower>(rider)->distance, static_cast<f32>(asset.arcLength.Length()));
}

class FakeSweepMeshes final : public ISweepMeshes {
public:
    std::optional<SweepHandle> UploadSweep(std::optional<SweepHandle> previous, const SweepMesh& mesh) override {
        ++uploads;
        lastVertices = mesh.vertices.size();
        if (previous) {
            return previous;
        }
        live[next] = true;
        const SweepHandle handle{next, next + 1000};
        ++next;
        return handle;
    }
    void ReleaseSweep(SweepHandle handle) override { live.erase(handle.mesh); }
    std::map<u32, bool> live;
    u32 next = 1;
    int uploads = 0;
    usize lastVertices = 0;
};

TEST(SweepSync, BuildsRebuildsAndReleasesMeshes) {
    ComponentRegistry registry;
    RegisterSceneComponents(registry);
    World world(registry);
    GeometryLibrary library;
    const u32 curve = library.AddCurve("s", MakeCurvePreset(CurvePreset::BSpline));
    FakeSweepMeshes meshes;
    SweepSync sync(meshes);

    const Entity e = world.Create();
    world.Add(e, LocalTransform{});
    CurveSweep sweep;
    sweep.curve = curve;
    sweep.material = 7;
    world.Add(e, sweep);
    EXPECT_TRUE(sync.Update(world, library));
    ASSERT_NE(world.GetConst<MeshRenderer>(e), nullptr);
    EXPECT_EQ(world.GetConst<MeshRenderer>(e)->mesh, 1001u);
    EXPECT_EQ(world.GetConst<MeshRenderer>(e)->material, 7u);
    EXPECT_FALSE(sync.Update(world, library)); // nothing changed
    EXPECT_EQ(meshes.uploads, 1);

    // A curve edit and a settings change rebuild in place (same ids).
    CurveData edited = library.Curve(curve)->data;
    edited.samples = 40;
    ASSERT_TRUE(library.UpdateCurve(curve, edited));
    EXPECT_TRUE(sync.Update(world, library));
    EXPECT_EQ(meshes.uploads, 2);
    EXPECT_EQ(meshes.lastVertices, 40u * 13u + 2u * 13u);
    world.Get<CurveSweep>(e)->width = 1.0f;
    EXPECT_TRUE(sync.Update(world, library));
    EXPECT_EQ(meshes.uploads, 3);
    EXPECT_EQ(world.GetConst<MeshRenderer>(e)->mesh, 1001u);
    // A material change only retargets the renderer.
    world.Get<CurveSweep>(e)->material = 9;
    EXPECT_TRUE(sync.Update(world, library));
    EXPECT_EQ(meshes.uploads, 3);
    EXPECT_EQ(world.GetConst<MeshRenderer>(e)->material, 9u);

    // Removing the sweep releases the mesh and unhooks the renderer.
    world.Remove<CurveSweep>(e);
    EXPECT_TRUE(sync.Update(world, library));
    EXPECT_TRUE(meshes.live.empty());
    EXPECT_EQ(world.GetConst<MeshRenderer>(e), nullptr);
    EXPECT_EQ(sync.Count(), 0u);

    // A destroyed node releases its mesh too.
    const Entity f = world.Create();
    world.Add(f, sweep);
    sync.Update(world, library);
    EXPECT_EQ(meshes.live.size(), 1u);
    world.Destroy(f);
    sync.Update(world, library);
    EXPECT_TRUE(meshes.live.empty());
}

} // namespace
} // namespace vt
