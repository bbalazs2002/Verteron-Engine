// Parametrization of curves and surfaces (docs/CurvesAndSurfaces.md 12.1, 12.2): the spacing methods, the
// domain, knots from the control polygon and arc-length resampling.

#include <gtest/gtest.h>

#include <cmath>

#include "geometry/curves/ArcLength.h"
#include "geometry/curves/CurveEditing.h"
#include "geometry/curves/CurveFile.h"
#include "geometry/curves/Interpolation.h"
#include "geometry/curves/Nurbs.h"

namespace vt {
namespace {

const std::vector<glm::dvec3> kPoints = {{0, 0, 0}, {1, 0.2, 0}, {1.4, 1.5, 0.3}, {3, 1.6, 0}, {5, 0, -1}, {6, 2, 0}};

std::vector<f64> Params(std::span<const glm::dvec3> points, const ParameterSpacing& spacing, bool closed = false) {
    std::vector<f64> params;
    std::string error;
    EXPECT_TRUE(ComputeParameters(points, spacing, closed, params, error)) << error;
    return params;
}

void ExpectSame(const std::vector<f64>& a, const std::vector<f64>& b, f64 tolerance = 1e-12) {
    ASSERT_EQ(a.size(), b.size());
    for (usize i = 0; i < a.size(); ++i) {
        EXPECT_NEAR(a[i], b[i], tolerance) << "parameter " << i;
    }
}

// The largest distance of the interpolated curve from its data points at their parameters.
f64 Residual(const CurveData& curve) {
    std::vector<f64> params;
    std::string error;
    EXPECT_TRUE(InterpolatedParameters(curve, params, error)) << error;
    const NurbsCurve nurbs = BuildNurbsCurve(curve);
    f64 worst = 0.0;
    for (usize i = 0; i < curve.interpolated->points.size(); ++i) {
        const f64 t = nurbs.start + params[i] * (nurbs.end - nurbs.start);
        worst = std::max(worst, glm::distance(CurvePoint(nurbs, t), curve.interpolated->points[i]));
    }
    return worst;
}

TEST(Parametrization, CentripetalExponentSpansUniformToChord) {
    ParameterSpacing spacing(Parametrization::Centripetal);
    spacing.exponent = 1.0;
    ExpectSame(Params(kPoints, spacing), Params(kPoints, Parametrization::ChordLength));
    spacing.exponent = 0.0;
    ExpectSame(Params(kPoints, spacing), Params(kPoints, Parametrization::Uniform));
    spacing.exponent = 0.5;
    ExpectSame(Params(kPoints, spacing), Params(kPoints, Parametrization::Centripetal));
}

TEST(Parametrization, FoleyNielsonEnlargesSharpTurns) {
    // Collinear points: no turns, so it is chord length.
    const std::vector<glm::dvec3> line = {{0, 0, 0}, {1, 0, 0}, {3, 0, 0}, {3.5, 0, 0}};
    ExpectSame(Params(line, Parametrization::FoleyNielson), Params(line, Parametrization::ChordLength));
    // A right-angle corner at point 2: its two segments get relatively more than with chord length.
    const std::vector<glm::dvec3> corner = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {2, 1, 0}, {2, 2, 0}};
    const std::vector<f64> chord = Params(corner, Parametrization::ChordLength);
    const std::vector<f64> fn = Params(corner, Parametrization::FoleyNielson);
    EXPECT_GT(fn[3] - fn[1], chord[3] - chord[1]);
    // Interpolation with it passes through the points.
    CurveData curve;
    std::string error;
    ASSERT_TRUE(InterpolateCurve(kPoints, 3, Parametrization::FoleyNielson, false, curve, error)) << error;
    EXPECT_LT(Residual(curve), 1e-9);
}

TEST(Parametrization, ArcLengthIntervalsFollowTheCurve) {
    for (const bool closed : {false, true}) {
        CurveData curve;
        std::string error;
        ASSERT_TRUE(InterpolateCurve(kPoints, 3, Parametrization::ArcLength, closed, curve, error)) << error;
        EXPECT_LT(Residual(curve), 1e-9);
        std::vector<f64> params;
        ASSERT_TRUE(InterpolatedParameters(curve, params, error)) << error;
        const NurbsCurve nurbs = BuildNurbsCurve(curve);
        const ArcLengthTable table(nurbs, 32);
        const f64 total = table.Length();
        for (usize i = 0; i + 1 < params.size(); ++i) {
            const f64 arc = table.DistanceAt(nurbs, params[i + 1]) - table.DistanceAt(nurbs, params[i]);
            EXPECT_NEAR(arc / total, params[i + 1] - params[i], 1e-6) << "segment " << i << (closed ? " (closed)" : "");
        }
    }
}

TEST(Parametrization, ManualIntervalsAreKeptThroughEdits) {
    ParameterSpacing manual(Parametrization::Manual);
    manual.intervals = {1, 1, 2, 2, 4};
    ExpectSame(Params(kPoints, manual), {0, 0.1, 0.2, 0.4, 0.6, 1.0});
    std::vector<f64> params;
    std::string error;
    manual.intervals.pop_back();
    EXPECT_FALSE(ComputeParameters(kPoints, manual, false, params, error)); // one per segment
    manual.intervals.push_back(0.0);
    EXPECT_FALSE(ComputeParameters(kPoints, manual, false, params, error)); // positive

    // Switching to manual starts from the current parameters: the control points do not move.
    CurveData curve;
    ASSERT_TRUE(InterpolateCurve(kPoints, 3, Parametrization::Centripetal, false, curve, error)) << error;
    const CurveData before = curve;
    ASSERT_TRUE(SetParametrization(curve, Parametrization::Manual, error)) << error;
    ASSERT_EQ(curve.interpolated->spacing.intervals.size(), kPoints.size() - 1);
    for (usize i = 0; i < curve.points.size(); ++i) {
        EXPECT_NEAR(glm::distance(curve.points[i], before.points[i]), 0.0, 1e-9);
    }
    // Inserting, deleting and closing keep one interval per segment.
    ASSERT_TRUE(InsertPoint(curve, 2, error)) << error;
    EXPECT_EQ(curve.interpolated->spacing.intervals.size(), curve.interpolated->points.size() - 1);
    ASSERT_TRUE(InsertPoint(curve, static_cast<u32>(curve.interpolated->points.size() - 1), error)) << error;
    EXPECT_EQ(curve.interpolated->spacing.intervals.size(), curve.interpolated->points.size() - 1);
    ASSERT_TRUE(DeletePoint(curve, 0, error)) << error;
    ASSERT_TRUE(DeletePoint(curve, 3, error)) << error;
    EXPECT_EQ(curve.interpolated->spacing.intervals.size(), curve.interpolated->points.size() - 1);
    ASSERT_TRUE(SetClosed(curve, true, error)) << error;
    EXPECT_EQ(curve.interpolated->spacing.intervals.size(), curve.interpolated->points.size());
    ASSERT_TRUE(DeletePoint(curve, 0, error)) << error;
    EXPECT_EQ(curve.interpolated->spacing.intervals.size(), curve.interpolated->points.size());
    ASSERT_TRUE(SetClosed(curve, false, error)) << error;
    EXPECT_EQ(curve.interpolated->spacing.intervals.size(), curve.interpolated->points.size() - 1);
    EXPECT_LT(Residual(curve), 1e-9);
}

TEST(Parametrization, DomainMapsTheKnotsWithoutChangingTheShape) {
    CurveData curve = MakeCurvePreset(CurvePreset::BSpline);
    const NurbsCurve unit = BuildNurbsCurve(curve);
    std::string error;
    ASSERT_TRUE(SetDomain(curve, {2.0, 7.0}, error)) << error;
    EXPECT_FALSE(SetDomain(curve, {3.0, 3.0}, error));
    const NurbsCurve mapped = BuildNurbsCurve(curve);
    EXPECT_DOUBLE_EQ(mapped.start, 2.0);
    EXPECT_NEAR(mapped.end, 7.0, 1e-12);
    for (int i = 0; i <= 10; ++i) {
        const f64 f = i / 10.0;
        EXPECT_NEAR(glm::distance(CurvePoint(unit, f), CurvePoint(mapped, 2.0 + 5.0 * f)), 0.0, 1e-12);
    }
    EXPECT_NEAR(ArcLengthTable(unit).Length(), ArcLengthTable(mapped).Length(), 1e-9);
    // The interpolation keeps the domain. (These zigzag points also make the arc-length iteration diverge:
    // it stops before that and still gives valid parameters.)
    ASSERT_TRUE(MakeInterpolating(curve, Parametrization::ArcLength, error)) << error;
    ASSERT_TRUE(curve.domain);
    EXPECT_EQ(*curve.domain, glm::dvec2(2.0, 7.0));
}

TEST(Parametrization, FilesKeepTheSpacingAndTheDomain) {
    CurveData curve;
    std::string error;
    ParameterSpacing spacing(Parametrization::Centripetal);
    spacing.exponent = 0.3;
    ASSERT_TRUE(InterpolateCurve(kPoints, 3, spacing, false, curve, error)) << error;
    curve.domain = glm::dvec2(-1.0, 4.0);
    CurveFileResult read = ParseCurveFile(WriteCurveFile(curve));
    ASSERT_TRUE(read.ok) << read.error;
    EXPECT_EQ(read.curve.interpolated->spacing, spacing);
    EXPECT_EQ(read.curve.domain, curve.domain);
    for (const Parametrization method : {Parametrization::FoleyNielson, Parametrization::ArcLength, Parametrization::Manual}) {
        ASSERT_TRUE(SetParametrization(curve, method, error)) << error;
        read = ParseCurveFile(WriteCurveFile(curve));
        ASSERT_TRUE(read.ok) << read.error;
        EXPECT_EQ(read.curve.interpolated->spacing, curve.interpolated->spacing) << ParametrizationName(method);
    }
    // A file without a domain keeps the knots' own range.
    curve.domain.reset();
    read = ParseCurveFile(WriteCurveFile(curve));
    ASSERT_TRUE(read.ok) << read.error;
    EXPECT_FALSE(read.curve.domain);

    // Surfaces: a spacing per direction and a domain per direction.
    SurfaceData surface = MakeSurfacePreset(SurfacePreset::Hill);
    ASSERT_TRUE(MakeInterpolating(surface, Parametrization::ChordLength, error)) << error;
    ASSERT_TRUE(SetParametrization(surface, 1, Parametrization::Manual, error)) << error;
    ParameterSpacing u(Parametrization::Centripetal);
    u.exponent = 0.7;
    ASSERT_TRUE(SetParametrization(surface, 0, u, error)) << error;
    ASSERT_TRUE(SetDomain(surface, 1, {0.0, 10.0}, error)) << error;
    const SurfaceFileResult again = ParseSurfaceFile(WriteSurfaceFile(surface));
    ASSERT_TRUE(again.ok) << again.error;
    EXPECT_EQ(again.surface.interpolated->spacing[0], surface.interpolated->spacing[0]);
    EXPECT_EQ(again.surface.interpolated->spacing[1], surface.interpolated->spacing[1]);
    EXPECT_FALSE(again.surface.domainU);
    EXPECT_EQ(again.surface.domainV, surface.domainV);
    const NurbsSurface nurbs = BuildNurbsSurface(again.surface);
    EXPECT_NEAR(nurbs.end.y, 10.0, 1e-12);

    // An older file: one method string for both directions.
    const std::string old = R"({"format": "verteron.surface", "version": 1, "kind": "bspline", "degree": [1, 1],
        "size": [2, 2], "points": [[0,0,0],[1,0,0],[0,0,1],[1,0,1]],
        "interpolated": {"points": [[0,0,0],[1,0,0],[0,0,1],[1,0,1]], "parametrization": "uniform"}})";
    const SurfaceFileResult legacy = ParseSurfaceFile(old);
    ASSERT_TRUE(legacy.ok) << legacy.error;
    EXPECT_EQ(legacy.surface.interpolated->spacing[0].method, Parametrization::Uniform);
    EXPECT_EQ(legacy.surface.interpolated->spacing[1].method, Parametrization::Uniform);
}

TEST(Parametrization, KnotsFromTheControlPolygon) {
    CurveData curve = MakeCurvePreset(CurvePreset::BSpline);
    curve.points[1] += glm::dvec4(3.0, 0.0, 0.0, 0.0); // uneven polygon
    std::string error;
    ASSERT_TRUE(KnotsFromControlPolygon(curve, Parametrization::ChordLength, error)) << error;
    ASSERT_EQ(curve.knots.size(), curve.points.size() + curve.degree + 1);
    EXPECT_EQ(curve.knots.front(), 0.0);
    EXPECT_EQ(curve.knots.back(), 1.0);
    EXPECT_FALSE(KnotsFromControlPolygon(curve, Parametrization::ArcLength, error));
    ASSERT_TRUE(SetClosed(curve, true, error)) << error;
    ASSERT_TRUE(KnotsFromControlPolygon(curve, Parametrization::Centripetal, error)) << error;
    EXPECT_EQ(curve.knots.size(), curve.points.size() + 1); // breakpoints of one period
    CurveData interpolated = curve;
    ASSERT_TRUE(MakeInterpolating(interpolated, Parametrization::Centripetal, error)) << error;
    EXPECT_FALSE(KnotsFromControlPolygon(interpolated, Parametrization::ChordLength, error));
}

TEST(Parametrization, ResampleByArcLengthSpacesThePointsEvenly) {
    CurveData curve = MakeCurvePreset(CurvePreset::Bezier);
    std::string error;
    ASSERT_TRUE(ResampleByArcLength(curve, 9, error)) << error;
    ASSERT_TRUE(curve.interpolated);
    ASSERT_EQ(curve.interpolated->points.size(), 9u);
    // The data points come from the original curve, evenly along it: equal chords on a smooth curve.
    f64 shortest = 1e9;
    f64 longest = 0.0;
    for (usize i = 0; i + 1 < curve.interpolated->points.size(); ++i) {
        const f64 d = glm::distance(curve.interpolated->points[i], curve.interpolated->points[i + 1]);
        shortest = std::min(shortest, d);
        longest = std::max(longest, d);
    }
    EXPECT_LT(longest / shortest, 1.05);
    EXPECT_LT(Residual(curve), 1e-9);
}

TEST(Parametrization, SurfacesUseASpacingPerDirection) {
    SurfaceData surface = MakeSurfacePreset(SurfacePreset::Hill);
    std::string error;
    ASSERT_TRUE(MakeInterpolating(surface, Parametrization::Uniform, error)) << error;
    const SurfaceData uniform = surface;
    ASSERT_TRUE(SetParametrization(surface, 0, Parametrization::ArcLength, error)) << error;
    EXPECT_EQ(surface.interpolated->spacing[0].method, Parametrization::ArcLength);
    EXPECT_EQ(surface.interpolated->spacing[1].method, Parametrization::Uniform);
    // Manual from the current parameters keeps the surface.
    const SurfaceData before = surface;
    ASSERT_TRUE(SetParametrization(surface, 0, Parametrization::Manual, error)) << error;
    EXPECT_EQ(surface.interpolated->spacing[0].intervals.size(), surface.size.x - 1);
    for (usize i = 0; i < surface.points.size(); ++i) {
        EXPECT_NEAR(glm::distance(surface.points[i], before.points[i]), 0.0, 1e-6);
    }
    (void)uniform;
}

} // namespace
} // namespace vt
