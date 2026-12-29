#pragma once

// Evaluation form of curves and surfaces (The NURBS Book, Piegl and Tiller): a degree, a full knot vector
// and weighted homogeneous control points (w*x, w*y, w*z, w). Built from CurveData/SurfaceData: Beziers get
// the knot vector [0..0, 1..1], uniform knots are expanded, and closed (periodic) shapes get their first
// `degree` control points repeated with a periodically extended knot vector. Everything is double; the GPU
// evaluators (engine/shaders/geometry) use the same algorithms in f32.

#include <span>
#include <vector>

#include "geometry/curves/CurveTypes.h"

namespace vt {

struct NurbsCurve {
    u32 degree = 0;
    std::vector<f64> knots;          // controlPoints.size() + degree + 1 values
    std::vector<glm::dvec4> points;  // weighted homogeneous
    f64 start = 0.0;                 // parameter domain [start, end]
    f64 end = 1.0;
    bool periodic = false;
};

struct NurbsSurface {
    glm::uvec2 degree{0, 0};
    std::vector<f64> knotsU;
    std::vector<f64> knotsV;
    glm::uvec2 size{0, 0};           // control points per direction (after periodic extension)
    std::vector<glm::dvec4> points;  // weighted homogeneous, row-major [v * size.x + u]
    glm::dvec2 start{0.0};
    glm::dvec2 end{1.0};
    glm::bvec2 periodic{false, false};
};

// A point of a curve with its first and second derivatives (zero when not requested).
struct CurveSample {
    glm::dvec3 position{0.0};
    glm::dvec3 d1{0.0};
    glm::dvec3 d2{0.0};
};

struct SurfaceSample {
    glm::dvec3 position{0.0};
    glm::dvec3 du{0.0};
    glm::dvec3 dv{0.0};
    // Unit; normalize(cross(dv, du)) as in Geommod, so a height field with u along +x and v along +z faces
    // +y. Where that degenerates (a pole, a collapsed edge) the normal of a point slightly inside is used.
    glm::dvec3 normal{0.0, 1.0, 0.0};
};

// --- Knot vectors ---------------------------------------------------------------------------------------

// [0 x (p+1), 1/(n-p), ..., 1 x (p+1)] for n control points (n >= p + 1).
std::vector<f64> UniformClampedKnots(u32 controlCount, u32 degree);
// i / n for i = 0..n (the breakpoints of a closed curve with n control points).
std::vector<f64> UniformBreakpoints(u32 controlCount);
// The full knot vector of a periodic B-spline: `breakpoints` (n + 1 values, one period) extended by
// `degree` knots on both sides. Its control points are the n points followed by the first `degree` again.
std::vector<f64> PeriodicKnots(std::span<const f64> breakpoints, u32 degree);

// --- B-spline basis (The NURBS Book A2.1-A2.3) ------------------------------------------------------------

// The knot span index i with knots[i] <= t < knots[i + 1], clamped to [degree, controlCount - 1].
u32 FindKnotSpan(u32 controlCount, u32 degree, f64 t, std::span<const f64> knots);
// The degree + 1 non-zero basis functions N[span - degree .. span] at t.
void BasisFunctions(u32 span, f64 t, u32 degree, std::span<const f64> knots, std::span<f64> out);
// The basis functions and their derivatives up to `order` (<= 2): out[k * (degree + 1) + j] is the k-th
// derivative of N[span - degree + j].
void BasisFunctionDerivatives(u32 span, f64 t, u32 degree, u32 order, std::span<const f64> knots,
                              std::span<f64> out);

// --- Curves and surfaces ----------------------------------------------------------------------------------

// The data must be valid (ValidateCurve / ValidateSurface).
NurbsCurve BuildNurbsCurve(const CurveData& curve);
NurbsSurface BuildNurbsSurface(const SurfaceData& surface);

// t is clamped to the domain. `order` (0..2) is the highest derivative computed.
CurveSample EvaluateCurve(const NurbsCurve& curve, f64 t, u32 order = 1);
glm::dvec3 CurvePoint(const NurbsCurve& curve, f64 t);

// (u, v) is clamped to the domain.
SurfaceSample EvaluateSurface(const NurbsSurface& surface, f64 u, f64 v);

// Bounding sphere of the control points: it contains the whole curve or surface when every weight is
// positive (convex hull property), so culling needs no GPU readback.
struct ControlBounds {
    glm::dvec3 center{0.0};
    f64 radius = 0.0;
};
ControlBounds ComputeControlBounds(std::span<const glm::dvec4> points);

} // namespace vt
