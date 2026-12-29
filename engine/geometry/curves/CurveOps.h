#pragma once

// Shape-editing operations on curves (docs/CurvesAndSurfaces.md, G1). All of them work on the homogeneous
// control points, so rational curves keep their exact shape. Each returns false with a message when the
// operation does not apply, and leaves its input unchanged then.

#include <string>
#include <utility>

#include "geometry/curves/CurveTypes.h"

namespace vt {

// Splits a Bezier curve at t (0 < t < 1) with de Casteljau's algorithm: [0, t] goes to `first`, [t, 1] to
// `second`, both of the same degree.
bool SplitBezier(const CurveData& curve, f64 t, CurveData& first, CurveData& second, std::string& error);

// Raises a Bezier curve's degree by one without changing its shape.
bool ElevateBezier(CurveData& curve, std::string& error);

// Lowers a Bezier curve's degree by one (Forrest): the control points are solved from both ends by inverting
// degree elevation and joined in the middle. Exact if the curve was elevated before, an approximation
// otherwise (the largest change of a control point is returned in `deviation`).
bool ReduceBezier(CurveData& curve, f64& deviation, std::string& error);

// Inserts the knot t into an open B-spline (Boehm), adding one control point; the shape is unchanged.
// Uniform knots are written out first.
bool InsertKnot(CurveData& curve, f64 t, std::string& error);

// Splits an open B-spline at t (inside its parameter range) into two open B-splines of the same degree.
bool SplitBSpline(const CurveData& curve, f64 t, CurveData& first, CurveData& second, std::string& error);

} // namespace vt
