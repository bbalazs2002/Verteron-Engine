#include <gtest/gtest.h>

#include <filesystem>
#include <map>

#include "asset/FileReader.h"
#include "geometry/curves/CurveEditing.h"
#include "geometry/curves/CurveFile.h"
#include "geometry/curves/Nurbs.h"
#include "project/ProjectGeometry.h"

namespace vt {
namespace {

// The closest distance from `p` to the curve, by dense sampling (good enough for 1e-6 on smooth curves
// with a Newton step not needed: the data points are hit at their own parameters exactly).
f64 DistanceToCurve(const NurbsCurve& curve, const glm::dvec3& p) {
    f64 best = 1e30;
    for (int i = 0; i <= 20000; ++i) {
        const f64 t = curve.start + (curve.end - curve.start) * i / 20000.0;
        best = std::min(best, glm::distance(CurvePoint(curve, t), p));
    }
    return best;
}

TEST(CurveEditing, PresetsAreValid) {
    std::string error;
    for (const CurvePreset preset : {CurvePreset::Bezier, CurvePreset::BSpline, CurvePreset::Circle, CurvePreset::Polyline}) {
        EXPECT_TRUE(ValidateCurve(MakeCurvePreset(preset), error)) << CurvePresetName(preset) << ": " << error;
    }
    for (const SurfacePreset preset : {SurfacePreset::BezierPatch, SurfacePreset::BSplinePatch, SurfacePreset::Hill}) {
        EXPECT_TRUE(ValidateSurface(MakeSurfacePreset(preset), error)) << SurfacePresetName(preset) << ": " << error;
    }
    // The circle preset is closed and exact: radius 2 everywhere, starting at (2, 0, 0).
    EXPECT_TRUE(MakeCurvePreset(CurvePreset::Circle).closed);
    const NurbsCurve circle = BuildNurbsCurve(MakeCurvePreset(CurvePreset::Circle));
    EXPECT_NEAR(glm::length(CurvePoint(circle, circle.start) - glm::dvec3(2, 0, 0)), 0.0, 1e-12);
    EXPECT_NEAR(glm::length(CurvePoint(circle, circle.end) - glm::dvec3(2, 0, 0)), 0.0, 1e-12);
    for (int i = 0; i <= 64; ++i) {
        const glm::dvec3 p = CurvePoint(circle, circle.start + (circle.end - circle.start) * i / 64.0);
        EXPECT_NEAR(glm::length(p), 2.0, 1e-12);
        EXPECT_NEAR(p.y, 0.0, 1e-12);
    }
}

TEST(CurveEditing, ClosedBreakpointsMayRepeatUpToTheDegree) {
    CurveData curve;
    curve.kind = CurveKind::BSpline;
    curve.degree = 2;
    curve.closed = true;
    curve.points = {{0, 0, 0, 1}, {1, 0, 0, 1}, {1, 0, 1, 1}, {0, 0, 1, 1}};
    std::string error;
    curve.knots = {0, 0, 0.5, 0.5, 1};
    EXPECT_TRUE(ValidateCurve(curve, error)) << error;
    curve.knots = {0, 0.5, 0.5, 0.5, 1}; // three times at degree 2
    EXPECT_FALSE(ValidateCurve(curve, error));
    curve.knots = {0, 0, 0.5, 1, 1}; // the last breakpoint is the first one again: three times
    EXPECT_FALSE(ValidateCurve(curve, error));
    curve.knots = {0, 0.5, 0.25, 0.75, 1};
    EXPECT_FALSE(ValidateCurve(curve, error));
    curve.knots = {0, 0, 0, 0, 0};
    EXPECT_FALSE(ValidateCurve(curve, error));
}

TEST(CurveEditing, MoveInsertDeleteKeepTheCurveValid) {
    CurveData curve = MakeCurvePreset(CurvePreset::BSpline);
    std::string error;
    const u32 indices[] = {0, 2};
    ASSERT_TRUE(MovePoints(curve, indices, {0, 1, 0}, error)) << error;
    EXPECT_DOUBLE_EQ(curve.points[0].y, 1.0);
    EXPECT_DOUBLE_EQ(curve.points[1].y, 0.0);
    EXPECT_DOUBLE_EQ(curve.points[2].y, 1.0);

    ASSERT_TRUE(InsertPoint(curve, 1, error)) << error;
    ASSERT_EQ(curve.points.size(), 7u);
    EXPECT_EQ(glm::dvec3(curve.points[2]), 0.5 * (glm::dvec3(curve.points[1]) + glm::dvec3(curve.points[3])));
    ASSERT_TRUE(InsertPoint(curve, 6, error)) << error; // at the end: continues the last segment
    EXPECT_EQ(curve.points.size(), 8u);
    ASSERT_TRUE(DeletePoint(curve, 0, error)) << error;
    EXPECT_EQ(curve.points.size(), 7u);

    // A cubic needs four points: deleting below that is refused and leaves the curve as it was.
    CurveData small = MakeCurvePreset(CurvePreset::Bezier);
    small.kind = CurveKind::BSpline;
    small.degree = 3;
    const CurveData copy = small;
    EXPECT_FALSE(DeletePoint(small, 0, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(small.points, copy.points);
    EXPECT_FALSE(MovePoints(small, std::vector<u32>{9}, {1, 0, 0}, error));
}

TEST(CurveEditing, WeightsDegreeAndClosure) {
    CurveData curve = MakeCurvePreset(CurvePreset::BSpline);
    std::string error;
    EXPECT_FALSE(SetWeight(curve, 1, 0.0, error)); // weights must stay positive
    ASSERT_TRUE(SetWeight(curve, 1, 2.5, error)) << error;
    EXPECT_DOUBLE_EQ(curve.points[1].w, 2.5);
    ASSERT_TRUE(SetDegree(curve, 2, error)) << error;
    EXPECT_EQ(curve.degree, 2u);
    EXPECT_FALSE(SetDegree(curve, 6, error)); // 6 points allow at most degree 5
    ASSERT_TRUE(SetClosed(curve, true, error)) << error;
    EXPECT_TRUE(curve.closed);
    CurveData bezier = MakeCurvePreset(CurvePreset::Bezier);
    EXPECT_FALSE(SetClosed(bezier, true, error));
    EXPECT_FALSE(SetDegree(bezier, 2, error));

    CurveData circle = MakeCurvePreset(CurvePreset::Circle);
    ASSERT_TRUE(MakeUniformKnots(circle, error)) << error;
    EXPECT_TRUE(circle.knots.empty());
}

TEST(CurveEditing, InterpolationFollowsTheMovedDataPoints) {
    CurveData curve = MakeCurvePreset(CurvePreset::Bezier);
    const std::vector<glm::dvec3> through = EditablePoints(curve);
    std::string error;
    ASSERT_TRUE(MakeInterpolating(curve, Parametrization::Centripetal, error)) << error;
    ASSERT_TRUE(curve.interpolated);
    EXPECT_EQ(curve.kind, CurveKind::BSpline);
    EXPECT_EQ(EditablePoints(curve), through);
    for (const glm::dvec3& p : through) {
        EXPECT_LT(DistanceToCurve(BuildNurbsCurve(curve), p), 1e-4);
    }
    // Moving a data point reinterpolates: the curve passes through the new position.
    const u32 index[] = {1};
    ASSERT_TRUE(MovePoints(curve, index, {0, 2, 0}, error)) << error;
    const glm::dvec3 moved = through[1] + glm::dvec3(0, 2, 0);
    EXPECT_EQ(curve.interpolated->points[1], moved);
    EXPECT_LT(DistanceToCurve(BuildNurbsCurve(curve), moved), 1e-4);
    ASSERT_TRUE(SetParametrization(curve, Parametrization::ChordLength, error)) << error;
    EXPECT_LT(DistanceToCurve(BuildNurbsCurve(curve), moved), 1e-4);
    EXPECT_FALSE(SetWeight(curve, 0, 2.0, error)); // interpolated weights are 1
    ASSERT_TRUE(InsertPoint(curve, 0, error)) << error;
    EXPECT_EQ(curve.interpolated->points.size(), 5u);
    EXPECT_EQ(curve.points.size(), 5u);

    // Baking keeps the control points and drops the data points.
    const std::vector<glm::dvec4> controls = curve.points;
    ASSERT_TRUE(BakeControlPoints(curve, error)) << error;
    EXPECT_FALSE(curve.interpolated);
    EXPECT_EQ(curve.points, controls);

    SurfaceData surface = MakeSurfacePreset(SurfacePreset::Hill);
    const std::vector<glm::dvec3> grid = EditablePoints(surface);
    ASSERT_TRUE(MakeInterpolating(surface, Parametrization::ChordLength, error)) << error;
    const u32 corner[] = {7};
    ASSERT_TRUE(MovePoints(surface, corner, {0, 1, 0}, error)) << error;
    EXPECT_EQ(surface.interpolated->points[7], grid[7] + glm::dvec3(0, 1, 0));
    ASSERT_TRUE(BakeControlPoints(surface, error)) << error;
    ASSERT_TRUE(SetDegree(surface, {2, 3}, error)) << error;
    EXPECT_EQ(surface.degree, glm::uvec2(2, 3));
}

// Stands in for GpuGeometry.
class CountingMeshes final : public ISurfaceMeshes {
public:
    void SyncGeometry(const GeometryLibrary& library) override {
        for (const u32 id : library.SurfaceIds()) {
            meshes.try_emplace(id, 700 + id);
        }
    }
    std::optional<u32> SurfaceMesh(u32 surface) const override {
        const auto it = meshes.find(surface);
        return it == meshes.end() ? std::nullopt : std::optional<u32>(it->second);
    }
    std::map<u32, u32> meshes;
};

TEST(ProjectGeometryEditing, CreatedAssetsAreWrittenOnSaveAndReadBack) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "vt_geometry_editing";
    fs::remove_all(root);
    fs::create_directories(root / "assets");
    GeometryLibrary library;
    CountingMeshes meshes;
    AssetCatalog catalog;
    ProjectGeometry project(library, meshes, catalog, root.string());

    const std::string curvePath = project.FreePath("assets/curves/Curve", kCurveExtension);
    EXPECT_EQ(curvePath, "assets/curves/Curve 1.vtcurve");
    const u32 curve = project.CreateCurve(curvePath, MakeCurvePreset(CurvePreset::Circle));
    ASSERT_NE(curve, 0u);
    EXPECT_EQ(catalog.CurveName(curve), curvePath);
    EXPECT_EQ(project.FreePath("assets/curves/Curve", kCurveExtension), "assets/curves/Curve 2.vtcurve");
    const u32 surface = project.CreateSurface("assets/surfaces/Surface 1.vtsurface", MakeSurfacePreset(SurfacePreset::Hill));
    ASSERT_NE(surface, 0u);
    EXPECT_EQ(catalog.MeshName(700 + surface), "assets/surfaces/Surface 1.vtsurface");
    EXPECT_TRUE(project.HasDirty());

    std::vector<std::string> written = project.WriteDirty();
    std::sort(written.begin(), written.end());
    ASSERT_EQ(written.size(), 2u);
    EXPECT_EQ(written[0], curvePath);
    EXPECT_FALSE(project.HasDirty());
    EXPECT_TRUE(fs::exists(root / curvePath));

    // An edit marks it dirty; the next save writes only that one.
    CurveData edited = library.Curve(curve)->data;
    edited.samples = 333;
    ASSERT_TRUE(library.UpdateCurve(curve, edited));
    project.MarkDirty(curvePath);
    project.MarkDirty("assets/not-ours.vtcurve"); // ignored
    EXPECT_EQ(project.WriteDirty(), std::vector<std::string>{curvePath});

    // A fresh project reads the files back.
    GeometryLibrary library2;
    CountingMeshes meshes2;
    AssetCatalog catalog2;
    ProjectGeometry project2(library2, meshes2, catalog2, root.string());
    const ProjectGeometryResult loaded = project2.LoadAll();
    EXPECT_EQ(loaded.loaded.size(), 2u);
    const std::optional<u32> again = library2.FindCurve(curvePath);
    ASSERT_TRUE(again);
    EXPECT_EQ(library2.Curve(*again)->data.samples, 333u);
    EXPECT_EQ(library2.Curve(*again)->data.knots, MakeCurvePreset(CurvePreset::Circle).knots);
    fs::remove_all(root);
}

} // namespace
} // namespace vt
