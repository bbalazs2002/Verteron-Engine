#pragma once

// Global interpolation (The NURBS Book 9.2): a B-spline curve through data points, and a Bezier or B-spline
// surface through a grid of points. Open curves use averaged knots, which satisfy the Schoenberg-Whitney
// condition, so the banded collocation matrix is totally positive and is solved without pivoting. Closed
// curves are periodic: a cyclic system solved by LU with partial pivoting.
//
// This replaces the Geommod interpolation, whose tridiagonal system is one column off (the curve missed
// the data points; docs/CurvesAndSurfaces.md, chapter 2).

#include <span>
#include <string>
#include <vector>

#include "geometry/curves/CurveTypes.h"

namespace vt {

// Most data points of a closed curve (the cyclic system is solved densely).
inline constexpr u32 kMaxClosedInterpolationPoints = 1024;
// Most data points per direction of a Bezier surface: higher degrees oscillate (Runge's phenomenon).
inline constexpr u32 kMaxBezierInterpolationPoints = 12;

// The parameter of each data point in [0, 1]. Closed: points.size() + 1 values, the last one (1) for the
// segment back to the first point. Fails if two consecutive points coincide (chord length, centripetal).
bool ComputeParameters(std::span<const glm::dvec3> points, Parametrization method, bool closed,
                       std::vector<f64>& out, std::string& error);

// The parameters of one direction (axis 0: u, 1: v) of a row-major grid: the average of the parameters of
// every line in that direction (lines that degenerate, like a pole, are left out).
bool ComputeGridParameters(std::span<const glm::dvec3> points, glm::uvec2 size, int axis, Parametrization method,
                           bool closed, std::vector<f64>& out, std::string& error);

// A B-spline of `degree` through `points` (control points = data points in number). On success `out` is a
// complete curve with explicit knots and its `interpolated` data set; its sample count is kept.
bool InterpolateCurve(std::span<const glm::dvec3> points, u32 degree, Parametrization method, bool closed,
                      CurveData& out, std::string& error);

// A surface through a row-major grid of `size` points (size.x along u). `kind` Bezier uses degree
// size - 1 (at most kMaxBezierInterpolationPoints per direction); B-spline uses `degree` and `closed`
// (the degree is lowered to size - 1 where the grid is smaller). The resolution of `out` is kept.
bool InterpolateSurface(std::span<const glm::dvec3> points, glm::uvec2 size, SurfaceKind kind, glm::uvec2 degree,
                        glm::bvec2 closed, Parametrization method, SurfaceData& out, std::string& error);

// Recomputes the control points from the curve's or surface's own `interpolated` data (after the editor
// moved a data point).
bool Reinterpolate(CurveData& curve, std::string& error);
bool Reinterpolate(SurfaceData& surface, std::string& error);

} // namespace vt
