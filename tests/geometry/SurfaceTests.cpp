#include <gtest/gtest.h>

#include <cmath>

#include "geometry/curves/CurveFile.h"
#include "geometry/curves/Interpolation.h"
#include "geometry/curves/Nurbs.h"

namespace vt {
namespace {

// The Geommod test grids (Headers/Surfaces/BezierSurfaceInterpolation.h), rows along v.
std::vector<glm::dvec3> OvershootGrid() {
    const f64 coords[] = {0.0, 0.5, 2.5, 4.5, 5.0};
    std::vector<glm::dvec3> grid;
    for (const f64 y : coords) {
        for (const f64 x : coords) {
            grid.push_back({x, std::exp(-((x - 2.5) * (x - 2.5) + (y - 2.5) * (y - 2.5)) / 5.0) * 3.0, y});
        }
    }
    return grid;
}

std::vector<glm::dvec3> LShapedDensityGrid() {
    std::vector<glm::dvec3> grid;
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) {
            const f64 x = std::pow(2.0, j) - 1.0;
            const f64 y = std::pow(2.0, i) - 1.0;
            grid.push_back({x, std::sin(x * 0.2) * y * 0.5, y});
        }
    }
    return grid;
}

std::vector<glm::dvec3> StretchingGrid() {
    std::vector<glm::dvec3> grid;
    for (int i = 0; i < 4; ++i) {
        f64 x = 0.0;
        for (int j = 0; j < 8; ++j) {
            x += j * 0.5;
            grid.push_back({x, (i % 2 == 0) ? 0.5 : -0.5, i * 2.0});
        }
    }
    return grid;
}

// The largest distance of a data point from the surface at the parameters the interpolation gave it.
f64 GridResidual(const SurfaceData& surface) {
    const NurbsSurface nurbs = BuildNurbsSurface(surface);
    const SurfaceInterpolation& data = *surface.interpolated;
    std::vector<f64> u;
    std::vector<f64> v;
    std::string error;
    EXPECT_TRUE(ComputeGridParameters(data.points, surface.size, 0, data.parametrization, false, u, error)) << error;
    EXPECT_TRUE(ComputeGridParameters(data.points, surface.size, 1, data.parametrization, false, v, error)) << error;
    f64 worst = 0.0;
    for (u32 j = 0; j < surface.size.y; ++j) {
        for (u32 i = 0; i < surface.size.x; ++i) {
            const glm::dvec3 p = EvaluateSurface(nurbs, u[i], v[j]).position;
            worst = std::max(worst, glm::distance(p, data.points[j * surface.size.x + i]));
        }
    }
    return worst;
}

TEST(Surfaces, BilinearPatchAndNormals) {
    SurfaceData plane;
    plane.kind = SurfaceKind::Bezier;
    plane.size = {2, 2};
    plane.points = {{0, 0, 0, 1}, {2, 0, 0, 1}, {0, 0, 2, 1}, {2, 0, 2, 1}}; // u along +x, v along +z
    std::string error;
    ASSERT_TRUE(ValidateSurface(plane, error)) << error;
    const NurbsSurface nurbs = BuildNurbsSurface(plane);
    const SurfaceSample s = EvaluateSurface(nurbs, 0.25, 0.75);
    EXPECT_NEAR(s.position.x, 0.5, 1e-12);
    EXPECT_NEAR(s.position.z, 1.5, 1e-12);
    EXPECT_NEAR(s.du.x, 2.0, 1e-12);
    EXPECT_NEAR(s.dv.z, 2.0, 1e-12);
    EXPECT_NEAR(s.normal.y, 1.0, 1e-12); // a height field faces up
}

TEST(Surfaces, DegenerateEdgeGetsAFiniteNormal) {
    // A cone-like patch: the whole v = 0 row collapses into the apex.
    SurfaceData cone;
    cone.kind = SurfaceKind::Bezier;
    cone.size = {3, 2};
    cone.points = {{0, 1, 0, 1}, {0, 1, 0, 1}, {0, 1, 0, 1}, {-1, 0, 1, 1}, {0, 0, 1.5, 1}, {1, 0, 1, 1}};
    const NurbsSurface nurbs = BuildNurbsSurface(cone);
    const SurfaceSample apex = EvaluateSurface(nurbs, 0.5, 0.0);
    EXPECT_TRUE(std::isfinite(apex.normal.x) && std::isfinite(apex.normal.y) && std::isfinite(apex.normal.z));
    EXPECT_NEAR(glm::length(apex.normal), 1.0, 1e-9);
    const SurfaceSample inside = EvaluateSurface(nurbs, 0.5, 0.5);
    EXPECT_GT(glm::dot(apex.normal, inside.normal), 0.5);
}

TEST(Surfaces, ClosedDirectionIsPeriodic) {
    // A tube: closed along u (around), open along v (along the axis).
    SurfaceData tube;
    tube.kind = SurfaceKind::BSpline;
    tube.degree = {3, 1};
    tube.closed = {true, false};
    tube.size = {6, 2};
    for (u32 v = 0; v < 2; ++v) {
        for (u32 u = 0; u < 6; ++u) {
            const f64 a = u * 2.0 * 3.14159265358979 / 6.0;
            tube.points.push_back({std::cos(a), v * 3.0, std::sin(a), 1.0});
        }
    }
    std::string error;
    ASSERT_TRUE(ValidateSurface(tube, error)) << error;
    const NurbsSurface nurbs = BuildNurbsSurface(tube);
    for (const f64 v : {0.0, 0.5, 1.0}) {
        const SurfaceSample a = EvaluateSurface(nurbs, nurbs.start.x, v);
        const SurfaceSample b = EvaluateSurface(nurbs, nurbs.end.x, v);
        EXPECT_NEAR(glm::distance(a.position, b.position), 0.0, 1e-12);
        EXPECT_NEAR(glm::distance(a.du, b.du), 0.0, 1e-9);
    }
}

TEST(Surfaces, InterpolationPassesThroughTheGrids) {
    struct Case {
        std::vector<glm::dvec3> grid;
        glm::uvec2 size;
    };
    const Case cases[] = {{OvershootGrid(), {5, 5}}, {LShapedDensityGrid(), {6, 6}}, {StretchingGrid(), {8, 4}}};
    for (const Case& c : cases) {
        for (const SurfaceKind kind : {SurfaceKind::Bezier, SurfaceKind::BSpline}) {
            SurfaceData surface;
            std::string error;
            for (const Parametrization method : {Parametrization::Uniform, Parametrization::ChordLength, Parametrization::Centripetal}) {
                ASSERT_TRUE(InterpolateSurface(c.grid, c.size, kind, {3, 3}, {false, false}, method, surface, error)) << error;
                EXPECT_LT(GridResidual(surface), 1e-9);
            }
        }
    }
}

TEST(Surfaces, InterpolatedPointsAreExactAtTheirParameters) {
    // A uniform parametrization makes the parameters known: (i / (n - 1), j / (m - 1)).
    const std::vector<glm::dvec3> grid = OvershootGrid();
    for (const SurfaceKind kind : {SurfaceKind::Bezier, SurfaceKind::BSpline}) {
        SurfaceData surface;
        std::string error;
        ASSERT_TRUE(InterpolateSurface(grid, {5, 5}, kind, {3, 3}, {false, false}, Parametrization::Uniform, surface, error))
            << error;
        const NurbsSurface nurbs = BuildNurbsSurface(surface);
        for (u32 v = 0; v < 5; ++v) {
            for (u32 u = 0; u < 5; ++u) {
                const glm::dvec3 p = EvaluateSurface(nurbs, u / 4.0, v / 4.0).position;
                EXPECT_NEAR(glm::distance(p, grid[v * 5 + u]), 0.0, 1e-9);
            }
        }
    }
}

TEST(Surfaces, BezierInterpolationIsLimited) {
    std::vector<glm::dvec3> grid;
    for (int v = 0; v < 13; ++v) {
        for (int u = 0; u < 3; ++u) {
            grid.push_back({u * 1.0, 0.0, v * 1.0});
        }
    }
    SurfaceData surface;
    std::string error;
    EXPECT_FALSE(InterpolateSurface(grid, {3, 13}, SurfaceKind::Bezier, {3, 3}, {false, false}, Parametrization::Uniform,
                                    surface, error));
    EXPECT_NE(error.find("B-spline"), std::string::npos);
    EXPECT_TRUE(InterpolateSurface(grid, {3, 13}, SurfaceKind::BSpline, {3, 3}, {false, false}, Parametrization::Uniform,
                                   surface, error)) << error;
    EXPECT_EQ(surface.degree, glm::uvec2(2, 3)); // lowered where the grid is small
}

TEST(SurfaceFile, RoundTripAndValidation) {
    SurfaceData surface;
    std::string error;
    ASSERT_TRUE(InterpolateSurface(StretchingGrid(), {8, 4}, SurfaceKind::BSpline, {3, 3}, {false, false},
                                   Parametrization::Centripetal, surface, error)) << error;
    surface.resolution = {64, 16};
    const std::string text = WriteSurfaceFile(surface);
    const SurfaceFileResult read = ParseSurfaceFile(text);
    ASSERT_TRUE(read.ok) << read.error;
    EXPECT_EQ(read.surface.points, surface.points);
    EXPECT_EQ(read.surface.knotsU, surface.knotsU);
    EXPECT_EQ(read.surface.knotsV, surface.knotsV);
    EXPECT_EQ(read.surface.resolution, surface.resolution);
    EXPECT_EQ(WriteSurfaceFile(read.surface), text);

    // Moving a data point and re-interpolating.
    SurfaceData moved = read.surface;
    moved.interpolated->points[9].y += 1.0;
    ASSERT_TRUE(Reinterpolate(moved, error)) << error;
    EXPECT_NE(moved.points, surface.points);

    const char* bad[] = {
        R"({"format": "verteron.surface", "version": 1, "kind": "bezier", "points": []})",
        R"({"format": "verteron.surface", "version": 1, "kind": "bezier", "size": [2, 2], "points": [[0,0,0],[1,0,0],[0,0,1]]})",
        R"({"format": "verteron.surface", "version": 1, "kind": "bezier", "size": [2, 2], "points": [[0,0,0],[1,0,0],[0,0,1],[1,0,1]], "resolution": [1, 8]})",
        R"({"format": "verteron.surface", "version": 1, "kind": "bspline", "degree": [3, 3], "size": [2, 2], "points": [[0,0,0],[1,0,0],[0,0,1],[1,0,1]]})",
        R"({"format": "verteron.surface", "version": 1, "kind": "bezier", "closed": [true, false], "size": [2, 2], "points": [[0,0,0],[1,0,0],[0,0,1],[1,0,1]]})",
    };
    for (const char* input : bad) {
        EXPECT_FALSE(ParseSurfaceFile(input).ok) << input;
    }
}

} // namespace
} // namespace vt
