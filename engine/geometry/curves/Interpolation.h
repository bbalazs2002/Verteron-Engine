#pragma once

// Global interpolation (The NURBS Book 9.2): a B-spline curve through data points, and a Bezier or B-spline
// surface through a grid of points. Open curves use averaged knots, which satisfy the Schoenberg-Whitney
// condition, so the banded collocation matrix is totally positive and is solved without pivoting. Closed
// curves are periodic: a cyclic system solved by LU with partial pivoting.
//
// This replaces the Geommod interpolation, whose tridiagonal system is one column off (the curve missed
// the data points; docs/CurvesAndSurfaces.md, chapter 2).

#include <array>
#include <span>
#include <string>
#include <vector>

#include "geometry/curves/CurveTypes.h"

namespace vt {

// Most data points of a closed curve (the cyclic system is solved densely).
inline constexpr u32 kMaxClosedInterpolationPoints = 1024;
// Most data points per direction of a Bezier surface: higher degrees oscillate (Runge's phenomenon).
inline constexpr u32 kMaxBezierInterpolationPoints = 12;

// Most iterations of the arc-length parametrization, and the parameter change below which it stops.
inline constexpr u32 kArcLengthIterations = 30;
inline constexpr f64 kArcLengthTolerance = 1e-9;

// The parameter of each point in [0, 1]. Closed: points.size() + 1 values, the last one (1) for the
// segment back to the first point. Fails if two consecutive points coincide (every method that measures
// distances) or if manual intervals do not match the segments. `degree` is the degree of the curve the
// parameters are for: only the arc-length method uses it (it interpolates).
bool ComputeParameters(std::span<const glm::dvec3> points, const ParameterSpacing& spacing, bool closed,
                       std::vector<f64>& out, std::string& error, u32 degree = 3);

// The parameters of one direction (axis 0: u, 1: v) of a row-major grid: the average of the parameters of
// every line in that direction (lines that degenerate, like a pole, are left out). The arc-length method
// measures at most 16 evenly chosen lines (with fewer iterations), to stay interactive on large grids.
bool ComputeGridParameters(std::span<const glm::dvec3> points, glm::uvec2 size, int axis, const ParameterSpacing& spacing,
                           bool closed, std::vector<f64>& out, std::string& error, u32 degree = 3);

// The averaged knot vector of an open B-spline of `degree` with one control point per parameter (The
// NURBS Book 9.8): clamped, inner knots the averages of `degree` consecutive parameters.
std::vector<f64> AveragedKnots(std::span<const f64> params, u32 degree);

// A B-spline of `degree` through `points` (control points = data points in number). On success `out` is a
// complete curve with explicit knots and its `interpolated` data set; its sample count and domain are kept.
bool InterpolateCurve(std::span<const glm::dvec3> points, u32 degree, const ParameterSpacing& spacing, bool closed,
                      CurveData& out, std::string& error);

// A surface through a row-major grid of `size` points (size.x along u). `kind` Bezier uses degree
// size - 1 (at most kMaxBezierInterpolationPoints per direction); B-spline uses `degree` and `closed`
// (the degree is lowered to size - 1 where the grid is smaller). The resolution and domains of `out` are kept.
bool InterpolateSurface(std::span<const glm::dvec3> points, glm::uvec2 size, SurfaceKind kind, glm::uvec2 degree,
                        glm::bvec2 closed, const std::array<ParameterSpacing, 2>& spacing, SurfaceData& out,
                        std::string& error);
// The same spacing in both directions.
bool InterpolateSurface(std::span<const glm::dvec3> points, glm::uvec2 size, SurfaceKind kind, glm::uvec2 degree,
                        glm::bvec2 closed, const ParameterSpacing& spacing, SurfaceData& out, std::string& error);

// The parameters the curve's data points have now (its `interpolated` spacing), in [0, 1].
bool InterpolatedParameters(const CurveData& curve, std::vector<f64>& out, std::string& error);

// Recomputes the control points from the curve's or surface's own `interpolated` data (after the editor
// moved a data point).
bool Reinterpolate(CurveData& curve, std::string& error);
bool Reinterpolate(SurfaceData& surface, std::string& error);

} // namespace vt
