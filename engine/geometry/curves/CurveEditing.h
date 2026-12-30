#pragma once

// Editing operations on authored curves and surfaces (docs/CurvesAndSurfaces.md chapter 6): the starting
// shapes of the Create menu, moving, inserting and deleting points, degree and closure changes, and the
// switch between interpolated and plain control points. Every operation works on a copy the caller owns
// and leaves it valid (ValidateCurve / ValidateSurface) or returns false with the reason and the input
// unchanged, so the editor can wrap each one in an undo step.
//
// The editable points are the data points of an interpolated shape (the control points follow from them)
// and the control points otherwise.

#include <span>
#include <string>
#include <vector>

#include "geometry/curves/CurveTypes.h"

namespace vt {

enum class CurvePreset : u8 { Bezier, BSpline, Circle, Polyline };
enum class SurfacePreset : u8 { BezierPatch, BSplinePatch, Hill };

const char* CurvePresetName(CurvePreset preset);
const char* SurfacePresetName(SurfacePreset preset);

// Starting shapes around the origin, a few units across, in the xz plane (the hill bulges along +y).
CurveData MakeCurvePreset(CurvePreset preset);
SurfaceData MakeSurfacePreset(SurfacePreset preset);

// ---- Points ----
std::vector<glm::dvec3> EditablePoints(const CurveData& curve);
std::vector<glm::dvec3> EditablePoints(const SurfaceData& surface);
// Moves the editable points at `indices` by `delta` (curve-local space); reinterpolates if needed.
bool MovePoints(CurveData& curve, std::span<const u32> indices, const glm::dvec3& delta, std::string& error);
bool MovePoints(SurfaceData& surface, std::span<const u32> indices, const glm::dvec3& delta, std::string& error);
// Inserts an editable point after `index`: halfway to the next one (or continuing the last segment at the
// end of an open curve). B-spline knots become uniform.
bool InsertPoint(CurveData& curve, u32 index, std::string& error);
bool DeletePoint(CurveData& curve, u32 index, std::string& error);
// Sets the weight of control point `index` (> 0; not for interpolated shapes, whose weights are 1).
bool SetWeight(CurveData& curve, u32 index, f64 weight, std::string& error);
bool SetWeight(SurfaceData& surface, u32 index, f64 weight, std::string& error);

// ---- Shape ----
// B-spline only: a new degree with uniform knots (or a new interpolation).
bool SetDegree(CurveData& curve, u32 degree, std::string& error);
bool SetDegree(SurfaceData& surface, glm::uvec2 degree, std::string& error);
// B-spline and polyline only (uniform knots afterwards).
bool SetClosed(CurveData& curve, bool closed, std::string& error);
// Replaces explicit knots with uniform ones.
bool MakeUniformKnots(CurveData& curve, std::string& error);
// The current editable points become data points the shape passes through (a Bezier or a polyline curve
// becomes a B-spline of degree min(3, points - 1)).
bool MakeInterpolating(CurveData& curve, const ParameterSpacing& spacing, std::string& error);
bool MakeInterpolating(SurfaceData& surface, const ParameterSpacing& spacing, std::string& error);
// Keeps the computed control points and drops the data points.
bool BakeControlPoints(CurveData& curve, std::string& error);
bool BakeControlPoints(SurfaceData& surface, std::string& error);

// ---- Parametrization (docs/CurvesAndSurfaces.md 12.1, 12.2) ----
// A new spacing of an interpolated shape's data points (a surface: per direction, axis 0 u, 1 v).
// Switching to manual without intervals starts from the current parameters (the shape stays).
bool SetParametrization(CurveData& curve, const ParameterSpacing& spacing, std::string& error);
bool SetParametrization(SurfaceData& surface, int axis, const ParameterSpacing& spacing, std::string& error);
// The parameter range [a, b] (a < b); the shape does not change.
bool SetDomain(CurveData& curve, const glm::dvec2& domain, std::string& error);
bool SetDomain(SurfaceData& surface, int axis, const glm::dvec2& domain, std::string& error);
// A B-spline with free control points: knots from its control polygon (the spacing's method applied to the
// control points; open: averaged knots, closed: breakpoints). Not arc length or manual.
bool KnotsFromControlPolygon(CurveData& curve, const ParameterSpacing& spacing, std::string& error);
// Reparametrizes by arc length: `count` points evenly spaced along the curve become the data points of a
// new interpolated B-spline (chord length, the same degree; a Bezier becomes a cubic B-spline). The shape
// changes slightly (it is resampled).
bool ResampleByArcLength(CurveData& curve, u32 count, std::string& error);

} // namespace vt
