#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <random>

#include "geometry/curves/ArcLength.h"
#include "geometry/curves/CurveFile.h"
#include "geometry/curves/CurveOps.h"
#include "geometry/curves/Interpolation.h"
#include "geometry/curves/Nurbs.h"

namespace vt {
namespace {

constexpr f64 kTight = 1e-9;

CurveData Bezier(std::vector<glm::dvec4> points) {
    CurveData curve;
    curve.kind = CurveKind::Bezier;
    curve.points = std::move(points);
    return curve;
}

// A full unit circle in the XY plane: 9 control points, quadratic, rational.
CurveData UnitCircle() {
    const f64 w = std::numbers::sqrt2 / 2.0;
    CurveData curve;
    curve.kind = CurveKind::BSpline;
    curve.degree = 2;
    curve.points = {{1, 0, 0, 1}, {1, 1, 0, w}, {0, 1, 0, 1}, {-1, 1, 0, w}, {-1, 0, 0, 1},
                    {-1, -1, 0, w}, {0, -1, 0, 1}, {1, -1, 0, w}, {1, 0, 0, 1}};
    curve.knots = {0, 0, 0, 0.25, 0.25, 0.5, 0.5, 0.75, 0.75, 1, 1, 1};
    return curve;
}

void ExpectNear(const glm::dvec3& a, const glm::dvec3& b, f64 tolerance) {
    EXPECT_NEAR(a.x, b.x, tolerance);
    EXPECT_NEAR(a.y, b.y, tolerance);
    EXPECT_NEAR(a.z, b.z, tolerance);
}

// Both curves trace the same points over their own domains, compared at matching fractions.
void ExpectSameShape(const NurbsCurve& a, const NurbsCurve& b, f64 tolerance) {
    for (int i = 0; i <= 50; ++i) {
        const f64 f = i / 50.0;
        ExpectNear(CurvePoint(a, a.start + f * (a.end - a.start)), CurvePoint(b, b.start + f * (b.end - b.start)), tolerance);
    }
}

TEST(Curves, QuadraticBezierMatchesTheFormula) {
    const glm::dvec3 p0{0, 0, 0}, p1{1, 2, 0}, p2{3, 0, 1};
    const NurbsCurve curve = BuildNurbsCurve(Bezier({{p0, 1}, {p1, 1}, {p2, 1}}));
    for (const f64 t : {0.0, 0.2, 0.5, 0.9, 1.0}) {
        const CurveSample s = EvaluateCurve(curve, t, 2);
        ExpectNear(s.position, (1 - t) * (1 - t) * p0 + 2 * t * (1 - t) * p1 + t * t * p2, kTight);
        ExpectNear(s.d1, 2.0 * (1 - t) * (p1 - p0) + 2.0 * t * (p2 - p1), kTight);
        ExpectNear(s.d2, 2.0 * (p2 - 2.0 * p1 + p0), kTight);
    }
}

TEST(Curves, RationalCircleIsExact) {
    std::string error;
    const CurveData data = UnitCircle();
    ASSERT_TRUE(ValidateCurve(data, error)) << error;
    const NurbsCurve circle = BuildNurbsCurve(data);
    for (int i = 0; i <= 100; ++i) {
        const CurveSample s = EvaluateCurve(circle, i / 100.0, 2);
        EXPECT_NEAR(glm::length(s.position), 1.0, kTight) << "t=" << i / 100.0;
        EXPECT_NEAR(glm::dot(s.position, glm::normalize(s.d1)), 0.0, 1e-7); // tangent is perpendicular
    }
    const ArcLengthTable table(circle);
    EXPECT_NEAR(table.Length(), 2.0 * std::numbers::pi, 1e-8);
}

TEST(Curves, BasisIsAPartitionOfUnityWithMatchingDerivatives) {
    std::mt19937 random(7);
    std::uniform_real_distribution<f64> unit(0.0, 1.0);
    for (u32 degree = 1; degree <= kMaxCurveDegree; degree += 2) {
        const u32 count = degree + 6;
        std::vector<f64> knots = UniformClampedKnots(count, degree);
        for (u32 i = degree + 1; i < count; ++i) {
            knots[i] = knots[i - 1] + unit(random) * 0.5 + 0.01; // irregular, increasing
        }
        const f64 last = knots[count - 1] + 0.3;
        for (u32 i = count; i < knots.size(); ++i) {
            knots[i] = last;
        }
        for (int sample = 0; sample < 20; ++sample) {
            const f64 t = knots[degree] + unit(random) * (last - knots[degree]);
            const u32 span = FindKnotSpan(count, degree, t, knots);
            ASSERT_LE(knots[span], t);
            ASSERT_TRUE(t < knots[span + 1] || span == count - 1);
            std::vector<f64> n(degree + 1);
            std::vector<f64> d(3 * (degree + 1));
            BasisFunctions(span, t, degree, knots, n);
            BasisFunctionDerivatives(span, t, degree, 2, knots, d);
            f64 sum = 0.0;
            f64 derivativeSum = 0.0;
            for (u32 j = 0; j <= degree; ++j) {
                sum += n[j];
                derivativeSum += d[(degree + 1) + j];
                EXPECT_NEAR(n[j], d[j], 1e-12);
                EXPECT_GE(n[j], -1e-12);
            }
            EXPECT_NEAR(sum, 1.0, 1e-12) << "degree " << degree;
            EXPECT_NEAR(derivativeSum, 0.0, 1e-8);
        }
    }
}

TEST(Curves, DerivativesMatchFiniteDifferences) {
    CurveData data;
    data.kind = CurveKind::BSpline;
    data.degree = 4;
    data.points = {{0, 0, 0, 1}, {1, 2, 0, 2}, {2, -1, 1, 0.5}, {4, 1, 0, 1}, {5, 3, 2, 1.5}, {6, 0, 0, 1}, {7, 1, 1, 1}};
    const NurbsCurve curve = BuildNurbsCurve(data);
    const f64 h = 1e-6;
    for (const f64 t : {0.1, 0.37, 0.5, 0.81}) {
        const CurveSample s = EvaluateCurve(curve, t, 2);
        ExpectNear(s.d1, (CurvePoint(curve, t + h) - CurvePoint(curve, t - h)) / (2 * h), 1e-5);
        ExpectNear(s.d2, (EvaluateCurve(curve, t + h, 1).d1 - EvaluateCurve(curve, t - h, 1).d1) / (2 * h), 1e-3);
    }
}

TEST(Curves, ClosedBSplineIsPeriodic) {
    CurveData data;
    data.kind = CurveKind::BSpline;
    data.degree = 3;
    data.closed = true;
    data.points = {{0, 0, 0, 1}, {2, 0, 0, 1}, {3, 2, 0, 1}, {1, 3, 1, 1}, {-1, 2, 0, 2}};
    std::string error;
    ASSERT_TRUE(ValidateCurve(data, error)) << error;
    const NurbsCurve curve = BuildNurbsCurve(data);
    EXPECT_TRUE(curve.periodic);
    const CurveSample a = EvaluateCurve(curve, curve.start, 2);
    const CurveSample b = EvaluateCurve(curve, curve.end, 2);
    ExpectNear(a.position, b.position, kTight);
    ExpectNear(a.d1, b.d1, 1e-8);
    ExpectNear(a.d2, b.d2, 1e-6);

    CurveData polyline;
    polyline.kind = CurveKind::Polyline;
    polyline.closed = true;
    polyline.points = {{0, 0, 0, 1}, {1, 0, 0, 1}, {1, 1, 0, 1}};
    ASSERT_TRUE(ValidateCurve(polyline, error)) << error;
    const NurbsCurve triangle = BuildNurbsCurve(polyline);
    EXPECT_NEAR(ArcLengthTable(triangle).Length(), 2.0 + std::numbers::sqrt2, kTight);
}

TEST(Curves, BezierSplitKeepsTheShape) {
    const CurveData data = Bezier({{0, 0, 0, 1}, {1, 3, 0, 2}, {3, 3, 1, 0.5}, {4, 0, 0, 1}});
    CurveData left, right;
    std::string error;
    ASSERT_TRUE(SplitBezier(data, 0.3, left, right, error)) << error;
    const NurbsCurve whole = BuildNurbsCurve(data);
    const NurbsCurve a = BuildNurbsCurve(left);
    const NurbsCurve b = BuildNurbsCurve(right);
    for (int i = 0; i <= 20; ++i) {
        const f64 f = i / 20.0;
        ExpectNear(CurvePoint(a, f), CurvePoint(whole, 0.3 * f), 1e-12);
        ExpectNear(CurvePoint(b, f), CurvePoint(whole, 0.3 + 0.7 * f), 1e-12);
    }
    EXPECT_FALSE(SplitBezier(data, 1.0, left, right, error));
}

TEST(Curves, ElevationAndReduction) {
    const CurveData original = Bezier({{0, 0, 0, 1}, {1, 2, 0, 1.5}, {3, 2, 1, 1}, {4, 0, 0, 1}});
    CurveData curve = original;
    std::string error;
    ASSERT_TRUE(ElevateBezier(curve, error)) << error;
    EXPECT_EQ(curve.points.size(), 5u);
    ExpectSameShape(BuildNurbsCurve(original), BuildNurbsCurve(curve), 1e-12);

    f64 deviation = -1.0;
    ASSERT_TRUE(ReduceBezier(curve, deviation, error)) << error;
    EXPECT_LT(deviation, 1e-12); // exact: the curve was elevated
    ASSERT_EQ(curve.points.size(), original.points.size());
    for (usize i = 0; i < curve.points.size(); ++i) {
        EXPECT_NEAR(glm::distance(curve.points[i], original.points[i]), 0.0, 1e-12);
    }

    // A genuine cubic cannot be a quadratic: the reduction approximates and reports how far it is.
    CurveData cubic = Bezier({{0, 0, 0, 1}, {1, 3, 0, 1}, {2, -3, 0, 1}, {3, 0, 0, 1}});
    ASSERT_TRUE(ReduceBezier(cubic, deviation, error)) << error;
    EXPECT_EQ(cubic.points.size(), 3u);
    EXPECT_GT(deviation, 0.1);
    ExpectNear(glm::dvec3(cubic.points.front()), {0, 0, 0}, kTight); // the ends stay
    ExpectNear(glm::dvec3(cubic.points.back()), {3, 0, 0}, kTight);

    CurveData line = Bezier({{0, 0, 0, 1}, {1, 0, 0, 1}});
    EXPECT_FALSE(ReduceBezier(line, deviation, error));
}

TEST(Curves, KnotInsertionAndSplitKeepTheShape) {
    CurveData data;
    data.kind = CurveKind::BSpline;
    data.degree = 3;
    data.points = {{0, 0, 0, 1}, {1, 2, 0, 1}, {2, -1, 1, 2}, {4, 1, 0, 1}, {5, 3, 2, 1}, {6, 0, 0, 1}};
    const NurbsCurve whole = BuildNurbsCurve(data);
    std::string error;
    CurveData inserted = data;
    ASSERT_TRUE(InsertKnot(inserted, 0.4, error)) << error;
    ASSERT_TRUE(InsertKnot(inserted, 0.4, error)) << error;
    EXPECT_EQ(inserted.points.size(), data.points.size() + 2);
    ExpectSameShape(whole, BuildNurbsCurve(inserted), 1e-12);
    ASSERT_TRUE(InsertKnot(inserted, 0.4, error)) << error;
    EXPECT_FALSE(InsertKnot(inserted, 0.4, error)); // already repeated `degree` times
    EXPECT_FALSE(InsertKnot(inserted, 1.5, error));

    CurveData left, right;
    ASSERT_TRUE(SplitBSpline(data, 0.62, left, right, error)) << error;
    const NurbsCurve a = BuildNurbsCurve(left);
    const NurbsCurve b = BuildNurbsCurve(right);
    EXPECT_NEAR(a.end, 0.62, kTight);
    EXPECT_NEAR(b.start, 0.62, kTight);
    for (int i = 0; i <= 20; ++i) {
        const f64 f = i / 20.0;
        ExpectNear(CurvePoint(a, 0.62 * f), CurvePoint(whole, 0.62 * f), 1e-12);
        ExpectNear(CurvePoint(b, 0.62 + 0.38 * f), CurvePoint(whole, 0.62 + 0.38 * f), 1e-12);
    }
}

// Every data point lies on the curve at its parameter.
f64 InterpolationResidual(const CurveData& curve) {
    const NurbsCurve nurbs = BuildNurbsCurve(curve);
    std::vector<f64> params;
    std::string error;
    EXPECT_TRUE(ComputeParameters(curve.interpolated->points, curve.interpolated->spacing, curve.closed, params, error, curve.degree));
    f64 worst = 0.0;
    for (usize i = 0; i < curve.interpolated->points.size(); ++i) {
        // The closest point is used, because even-degree closed curves shift their parameters.
        worst = std::max(worst, FindClosestPoint(nurbs, curve.interpolated->points[i]).distance);
        if (!curve.closed) {
            worst = std::max(worst, glm::distance(CurvePoint(nurbs, params[i]), curve.interpolated->points[i]));
        }
    }
    return worst;
}

TEST(Curves, InterpolationPassesThroughThePoints) {
    // The point set on which the Geommod interpolation missed by 7.6 units (docs/CurvesAndSurfaces.md).
    const std::vector<glm::dvec3> zigzag{{0, 0, 0}, {1, 2, 0}, {3, 3, 0}, {4, 0, 0}, {6, 1, 0}, {7, 3, 0}};
    std::vector<glm::dvec3> spiral;
    for (int i = 0; i < 40; ++i) {
        spiral.push_back({std::cos(i * 0.4) * (1 + i * 0.1), std::sin(i * 0.4) * (1 + i * 0.1), i * 0.05});
    }
    const std::vector<glm::dvec3>* sets[] = {&zigzag, &spiral};
    for (const std::vector<glm::dvec3>* points : sets) {
        for (const u32 degree : {1u, 2u, 3u, 5u}) {
            for (const Parametrization method : {Parametrization::Uniform, Parametrization::ChordLength, Parametrization::Centripetal}) {
                CurveData curve;
                std::string error;
                ASSERT_TRUE(InterpolateCurve(*points, degree, method, false, curve, error)) << error;
                EXPECT_LT(InterpolationResidual(curve), 1e-9) << "degree " << degree;
                EXPECT_EQ(curve.points.size(), points->size());
            }
        }
    }
}

TEST(Curves, ClosedInterpolationPassesThroughThePoints) {
    std::vector<glm::dvec3> loop;
    for (int i = 0; i < 9; ++i) {
        const f64 a = i * 2.0 * std::numbers::pi / 9.0;
        loop.push_back({std::cos(a) * (2 + (i % 3)), std::sin(a) * 2, (i % 2) * 0.5});
    }
    for (const u32 degree : {2u, 3u, 4u}) {
        CurveData curve;
        std::string error;
        ASSERT_TRUE(InterpolateCurve(loop, degree, Parametrization::Centripetal, true, curve, error)) << error;
        EXPECT_TRUE(curve.closed);
        EXPECT_LT(InterpolationResidual(curve), 1e-8) << "degree " << degree;
        const NurbsCurve nurbs = BuildNurbsCurve(curve);
        ExpectNear(EvaluateCurve(nurbs, nurbs.start, 1).d1, EvaluateCurve(nurbs, nurbs.end, 1).d1, 1e-7);

        // Moving a data point and re-interpolating keeps it on the curve.
        curve.interpolated->points[4] += glm::dvec3(0.5, 0.25, 0);
        ASSERT_TRUE(Reinterpolate(curve, error)) << error;
        EXPECT_LT(InterpolationResidual(curve), 1e-8);
    }
}

TEST(Curves, InterpolationRejectsBadInput) {
    CurveData curve;
    std::string error;
    const std::vector<glm::dvec3> repeated{{0, 0, 0}, {1, 0, 0}, {1, 0, 0}, {2, 1, 0}};
    EXPECT_FALSE(InterpolateCurve(repeated, 3, Parametrization::Centripetal, false, curve, error));
    EXPECT_NE(error.find("coincide"), std::string::npos);
    const std::vector<glm::dvec3> few{{0, 0, 0}, {1, 0, 0}};
    EXPECT_FALSE(InterpolateCurve(few, 3, Parametrization::Uniform, false, curve, error));
}

TEST(Curves, ArcLengthAndClosestPoint) {
    CurveData line;
    line.kind = CurveKind::Polyline;
    line.points = {{0, 0, 0, 1}, {3, 4, 0, 1}, {3, 4, 12, 1}};
    const NurbsCurve polyline = BuildNurbsCurve(line);
    const ArcLengthTable lineTable(polyline);
    EXPECT_NEAR(lineTable.Length(), 17.0, kTight);

    const NurbsCurve circle = BuildNurbsCurve(UnitCircle());
    const ArcLengthTable table(circle);
    for (int i = 0; i <= 10; ++i) {
        const f64 distance = table.Length() * i / 10.0;
        const f64 t = table.ParameterAt(circle, distance);
        EXPECT_NEAR(table.DistanceAt(circle, t), distance, 1e-9);
        // On a circle, distance = angle.
        const glm::dvec3 p = CurvePoint(circle, t);
        const f64 angle = std::atan2(p.y, p.x);
        EXPECT_NEAR(std::remainder(angle - distance, 2.0 * std::numbers::pi), 0.0, 1e-8);
    }

    const ClosestPoint closest = FindClosestPoint(circle, {3, 3, 1});
    EXPECT_NEAR(closest.distance, std::sqrt(std::pow(std::sqrt(18.0) - 1.0, 2) + 1.0), 1e-9);
    ExpectNear(closest.position, glm::dvec3(std::numbers::sqrt2 / 2, std::numbers::sqrt2 / 2, 0), 1e-9);
}

TEST(Curves, ControlBoundsContainTheCurve) {
    CurveData data;
    data.kind = CurveKind::BSpline;
    data.degree = 3;
    data.points = {{0, 0, 0, 1}, {5, 2, 0, 3}, {2, -4, 1, 1}, {4, 1, 7, 0.5}, {-3, 3, 2, 1}, {6, 0, 0, 1}};
    const ControlBounds bounds = ComputeControlBounds(data.points);
    const NurbsCurve curve = BuildNurbsCurve(data);
    for (int i = 0; i <= 200; ++i) {
        EXPECT_LE(glm::distance(CurvePoint(curve, i / 200.0), bounds.center), bounds.radius);
    }
}

TEST(CurveFile, RoundTripAndValidation) {
    CurveData curve = UnitCircle();
    curve.samples = 256;
    const std::string text = WriteCurveFile(curve);
    const CurveFileResult read = ParseCurveFile(text);
    ASSERT_TRUE(read.ok) << read.error;
    EXPECT_TRUE(read.warnings.empty());
    EXPECT_EQ(read.curve.points, curve.points);
    EXPECT_EQ(read.curve.knots, curve.knots);
    EXPECT_EQ(read.curve.samples, 256u);
    EXPECT_EQ(WriteCurveFile(read.curve), text);

    CurveData interpolated;
    std::string error;
    ASSERT_TRUE(InterpolateCurve(std::vector<glm::dvec3>{{0, 0, 0}, {1, 1, 0}, {2, 0, 1}, {3, 2, 0}}, 3,
                                 Parametrization::ChordLength, false, interpolated, error)) << error;
    const CurveFileResult again = ParseCurveFile(WriteCurveFile(interpolated));
    ASSERT_TRUE(again.ok) << again.error;
    ASSERT_TRUE(again.curve.interpolated.has_value());
    EXPECT_EQ(again.curve.interpolated->spacing.method, Parametrization::ChordLength);
    EXPECT_EQ(again.curve.interpolated->points, interpolated.interpolated->points);

    const CurveFileResult tolerant = ParseCurveFile(
        R"({"format": "verteron.curve", "version": 1, "kind": "bezier", "points": [[0,0,0],[1,1,0],[2,0,0]], "colour": "red"})");
    ASSERT_TRUE(tolerant.ok) << tolerant.error;
    ASSERT_EQ(tolerant.warnings.size(), 1u);
    EXPECT_EQ(CurveDegree(tolerant.curve), 2u);

    const char* bad[] = {
        R"({"format": "verteron.scene", "version": 1})",
        R"({"format": "verteron.curve", "version": 2, "kind": "bezier", "points": [[0,0,0],[1,0,0]]})",
        R"({"format": "verteron.curve", "version": 1, "kind": "spiral", "points": [[0,0,0],[1,0,0]]})",
        R"({"format": "verteron.curve", "version": 1, "kind": "bezier", "points": [[0,0,0,0],[1,0,0]]})",
        R"({"format": "verteron.curve", "version": 1, "kind": "bspline", "degree": 3, "points": [[0,0,0],[1,0,0]]})",
        R"({"format": "verteron.curve", "version": 1, "kind": "bspline", "degree": 1, "points": [[0,0,0],[1,0,0]], "knots": [0, 1]})",
        R"({"format": "verteron.curve", "version": 1, "kind": "bezier", "points": [[0,0,0],[1,0,0]], "samples": 1})",
        R"({"format": "verteron.curve", "version": 1, "kind": "bezier", "closed": true, "points": [[0,0,0],[1,0,0]]})",
        R"({"format": "verteron.curve", "version": 1, "kind": "bezier", "points": [[0,0,"x"],[1,0,0]]})",
    };
    for (const char* input : bad) {
        const CurveFileResult result = ParseCurveFile(input);
        EXPECT_FALSE(result.ok) << input;
        EXPECT_FALSE(result.error.empty()) << input;
    }
}

} // namespace
} // namespace vt
