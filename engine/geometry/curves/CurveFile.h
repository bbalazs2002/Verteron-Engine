#pragma once

// The .vtcurve and .vtsurface asset files (docs/CurvesAndSurfaces.md 4.1): JSON, read tolerantly like scene
// files (unknown fields are skipped with a warning), validated with ValidateCurve / ValidateSurface.
//
//   {"format": "verteron.curve", "version": 1, "kind": "bspline", "degree": 3, "closed": false,
//    "points": [[x, y, z, w], ...], "knots": null, "samples": 128, "interpolated": null}
//   {"format": "verteron.surface", "version": 1, "kind": "bspline", "degree": [3, 3], "closed": [false, false],
//    "size": [nu, nv], "points": [...], "knots": [null, null], "resolution": [32, 32], "interpolated": null}
//
// A point may omit w ([x, y, z] means weight 1). "interpolated" is {"points": [[x, y, z], ...],
// "parametrization": "uniform" | "chord" | "centripetal" | "foley-nielson" | "arc-length" | "manual",
// "exponent": 0.5 (centripetal), "intervals": [...] (manual, one per segment)}; on a surface each of the
// three may also be a pair [u, v]. Optional "domain": [a, b] (a surface: [[a, b], [c, d]], either may be
// null), the parameter range the knots are mapped onto; missing: the knots' own range (CurvesAndSurfaces 12.1).

#include <string>
#include <string_view>
#include <vector>

#include "geometry/curves/CurveTypes.h"

namespace vt {

inline constexpr std::string_view kCurveFormat = "verteron.curve";
inline constexpr std::string_view kSurfaceFormat = "verteron.surface";
inline constexpr u32 kCurveFormatVersion = 1;
inline constexpr std::string_view kCurveExtension = ".vtcurve";
inline constexpr std::string_view kSurfaceExtension = ".vtsurface";

struct CurveFileResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
    CurveData curve;
};

struct SurfaceFileResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
    SurfaceData surface;
};

CurveFileResult ParseCurveFile(std::string_view text);
SurfaceFileResult ParseSurfaceFile(std::string_view text);

std::string WriteCurveFile(const CurveData& curve);
std::string WriteSurfaceFile(const SurfaceData& surface);

std::string_view CurveKindName(CurveKind kind);
std::string_view SurfaceKindName(SurfaceKind kind);
std::string_view ParametrizationName(Parametrization method);

} // namespace vt
