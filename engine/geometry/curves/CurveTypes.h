#pragma once

// Parametric curves and surfaces as authored (docs/CurvesAndSurfaces.md): the content of a .vtcurve or
// .vtsurface asset. Control points are homogeneous: xyz is the position and w the weight (> 0, 1 for
// non-rational), stored unweighted; evaluation multiplies them out. A Bezier is evaluated as a B-spline
// with the knot vector [0 ... 0, 1 ... 1].

#include <array>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "core/Base.h"

namespace vt {

// Highest degree of a curve and of a surface in each direction (the GPU evaluators use fixed arrays).
inline constexpr u32 kMaxCurveDegree = 15;
// Bounds of a curve's sample count and of a surface's grid resolution per direction.
inline constexpr u32 kMinCurveSamples = 2;
inline constexpr u32 kMaxCurveSamples = 4096;
inline constexpr u32 kMinSurfaceResolution = 2;
inline constexpr u32 kMaxSurfaceResolution = 256;
// Most control points a curve or a surface (in total) may have.
inline constexpr u32 kMaxCurvePoints = 4096;
inline constexpr u32 kMaxSurfacePoints = 65536;

enum class CurveKind : u32 { Bezier = 0, BSpline = 1, Polyline = 2 };
enum class SurfaceKind : u32 { Bezier = 0, BSpline = 1 };

// How parameters are assigned to points (docs/CurvesAndSurfaces.md 12.1): to the data points of an
// interpolation, or to the control points when knots are made from the control polygon.
//   Uniform        equal intervals;
//   ChordLength    intervals proportional to the distances;
//   Centripetal    distance ^ exponent (0.5 by default; 0 is uniform, 1 chord length);
//   FoleyNielson   chord length enlarged at sharp turns (Foley and Nielson 1989, with Euclidean distances);
//   ArcLength      iterative: the intervals become the arc lengths of the interpolated curve between its
//                  data points (approximate: only a straight line is exactly arc-length parametrized);
//   Manual         the intervals given by hand (relative values, one per segment).
enum class Parametrization : u32 { Uniform = 0, ChordLength = 1, Centripetal = 2, FoleyNielson = 3, ArcLength = 4, Manual = 5 };
inline constexpr u32 kParametrizationCount = 6;
inline constexpr f64 kDefaultCentripetalExponent = 0.5;

struct ParameterSpacing {
    Parametrization method = Parametrization::Centripetal;
    f64 exponent = kDefaultCentripetalExponent; // Centripetal only, in [0, 1]
    std::vector<f64> intervals;                 // Manual only: one positive value per segment

    ParameterSpacing() = default;
    ParameterSpacing(Parametrization m) : method(m) {} // NOLINT(google-explicit-constructor): a plain method
    bool operator==(const ParameterSpacing&) const = default;
};

struct CurveInterpolation {
    std::vector<glm::dvec3> points; // the data points the curve passes through
    ParameterSpacing spacing;
};

struct CurveData {
    CurveKind kind = CurveKind::BSpline;
    // B-spline only; a Bezier's degree is its point count - 1 and a polyline's is 1.
    u32 degree = 3;
    // B-spline and polyline: the curve is periodic (the last point connects back to the first).
    bool closed = false;
    std::vector<glm::dvec4> points;
    // B-spline only, empty for uniform knots. Open: points + degree + 1 non-decreasing values. Closed: the
    // points + 1 strictly increasing breakpoints of one period.
    std::vector<f64> knots;
    u32 samples = 128; // GPU sample count (lines, sweeps)
    // The parameter range of the whole curve, if set: the knot vector mapped affinely onto
    // [domain.x, domain.y] (the shape does not change). Unset: the knots' own range ([0, 1] for uniform
    // knots and Beziers). Queries and the SDK use normalized parameters or arc length.
    std::optional<glm::dvec2> domain;
    // Set if the control points were computed from data points (the editor moves those).
    std::optional<CurveInterpolation> interpolated;
};

struct SurfaceInterpolation {
    std::vector<glm::dvec3> points; // row-major grid of `size`, like SurfaceData::points
    // Per direction (u, v); manual intervals: size.x - 1 (+ 1 if closed) along u, likewise along v.
    std::array<ParameterSpacing, 2> spacing{ParameterSpacing(Parametrization::ChordLength), ParameterSpacing(Parametrization::ChordLength)};
};

struct SurfaceData {
    SurfaceKind kind = SurfaceKind::BSpline;
    glm::uvec2 degree{3, 3};      // B-spline only (a Bezier's is size - 1)
    glm::bvec2 closed{false, false}; // B-spline only, per direction (u, v)
    glm::uvec2 size{4, 4};        // control points along u (columns) and v (rows)
    std::vector<glm::dvec4> points; // row-major: points[v * size.x + u]
    std::vector<f64> knotsU;       // like CurveData::knots, per direction
    std::vector<f64> knotsV;
    glm::uvec2 resolution{32, 32}; // GPU grid vertices per direction
    std::optional<glm::dvec2> domainU; // the parameter range per direction, like CurveData::domain
    std::optional<glm::dvec2> domainV;
    std::optional<SurfaceInterpolation> interpolated;
};

// The effective degree of a curve (Bezier: points - 1, polyline: 1).
u32 CurveDegree(const CurveData& curve);
glm::uvec2 SurfaceDegree(const SurfaceData& surface);

// Checks the structural rules above; on failure returns false and describes the first problem.
bool ValidateCurve(const CurveData& curve, std::string& error);
bool ValidateSurface(const SurfaceData& surface, std::string& error);

} // namespace vt
