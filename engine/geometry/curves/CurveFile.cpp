#include "geometry/curves/CurveFile.h"

#include <array>
#include <cmath>
#include <initializer_list>

#include "core/Format.h"
#include "core/serialization/Json.h"

namespace vt {
namespace {

// Shared reading state: the parsed document, the first error and the warnings.
struct Reader {
    const JsonValue& root;
    std::string error;
    std::vector<std::string> warnings;

    bool Failed() const { return !error.empty(); }
    void Fail(std::string message) {
        if (error.empty()) {
            error = std::move(message);
        }
    }

    // Warns about every top-level field that is not in `known`.
    void WarnUnknown(std::initializer_list<std::string_view> known) {
        for (const auto& [key, value] : root.AsObject()) {
            bool found = false;
            for (const std::string_view k : known) {
                found = found || key == k;
            }
            if (!found) {
                warnings.push_back(Format("unknown field \"{}\" ignored", key));
            }
        }
    }

    bool Number(const JsonValue& value, std::string_view what, f64& out) {
        if (!value.IsNumber() || !std::isfinite(value.AsNumber())) {
            Fail(Format("{} must be a number", what));
            return false;
        }
        out = value.AsNumber();
        return true;
    }

    bool Unsigned(const JsonValue& value, std::string_view what, u32& out) {
        f64 number = 0.0;
        if (!Number(value, what, number)) {
            return false;
        }
        if (number < 0.0 || number > 1e9 || number != std::floor(number)) {
            Fail(Format("{} must be a non-negative whole number", what));
            return false;
        }
        out = static_cast<u32>(number);
        return true;
    }

    bool Bool(const JsonValue& value, std::string_view what, bool& out) {
        if (!value.IsBool()) {
            Fail(Format("{} must be true or false", what));
            return false;
        }
        out = value.AsBool();
        return true;
    }

    // [x, y, z] or [x, y, z, w].
    bool Point(const JsonValue& value, std::string_view what, glm::dvec4& out, bool allowWeight) {
        const auto& items = value.AsArray();
        if (!value.IsArray() || items.size() < 3 || items.size() > (allowWeight ? 4u : 3u)) {
            Fail(Format("{} must be [x, y, z{}]", what, allowWeight ? "] or [x, y, z, w" : ""));
            return false;
        }
        out.w = 1.0;
        for (usize i = 0; i < items.size(); ++i) {
            if (!Number(items[i], what, out[static_cast<glm::length_t>(i)])) {
                return false;
            }
        }
        return true;
    }

    bool Points(const JsonValue* value, std::string_view what, usize limit, std::vector<glm::dvec4>& out) {
        if (value == nullptr || !value->IsArray()) {
            Fail(Format("\"{}\" must be an array of points", what));
            return false;
        }
        if (value->AsArray().size() > limit) {
            Fail(Format("\"{}\" has more than {} points", what, limit));
            return false;
        }
        out.clear();
        out.reserve(value->AsArray().size());
        for (const JsonValue& item : value->AsArray()) {
            glm::dvec4 p{0.0};
            if (!Point(item, Format("a point of \"{}\"", what), p, true)) {
                return false;
            }
            out.push_back(p);
        }
        return true;
    }

    bool Knots(const JsonValue* value, std::string_view what, std::vector<f64>& out) {
        out.clear();
        if (value == nullptr || value->IsNull()) {
            return true;
        }
        if (!value->IsArray() || value->AsArray().size() > kMaxSurfacePoints + 2 * kMaxCurveDegree + 2) {
            Fail(Format("\"{}\" must be null or an array of numbers", what));
            return false;
        }
        for (const JsonValue& item : value->AsArray()) {
            f64 knot = 0.0;
            if (!Number(item, Format("a value of \"{}\"", what), knot)) {
                return false;
            }
            out.push_back(knot);
        }
        return true;
    }

    bool Method(const JsonValue* value, Parametrization& out) {
        const std::string& name = value != nullptr ? value->AsString() : std::string();
        if (name == "uniform") {
            out = Parametrization::Uniform;
        } else if (name == "chord") {
            out = Parametrization::ChordLength;
        } else if (name == "centripetal") {
            out = Parametrization::Centripetal;
        } else {
            Fail("\"parametrization\" must be \"uniform\", \"chord\" or \"centripetal\"");
            return false;
        }
        return true;
    }

    bool DataPoints(const JsonValue& value, usize limit, std::vector<glm::dvec3>& points, Parametrization& method) {
        if (!value.IsObject()) {
            Fail("\"interpolated\" must be null or an object");
            return false;
        }
        const JsonValue* list = value.Find("points");
        if (list == nullptr || !list->IsArray() || list->AsArray().size() > limit) {
            Fail("\"interpolated.points\" must be an array of points");
            return false;
        }
        for (const JsonValue& item : list->AsArray()) {
            glm::dvec4 p{0.0};
            if (!Point(item, "an interpolated point", p, false)) {
                return false;
            }
            points.emplace_back(p);
        }
        return Method(value.Find("parametrization"), method);
    }

    // A pair like "degree": [3, 3].
    template <typename T, typename Read>
    bool Pair(const JsonValue* value, std::string_view what, T& out, Read read) {
        if (value == nullptr) {
            return true; // keep the default
        }
        if (!value->IsArray() || value->AsArray().size() != 2) {
            Fail(Format("\"{}\" must be a pair [u, v]", what));
            return false;
        }
        for (int axis = 0; axis < 2; ++axis) {
            if (!read(value->AsArray()[static_cast<usize>(axis)], out[axis])) {
                return false;
            }
        }
        return true;
    }
};

bool CheckHeader(const JsonValue& root, std::string_view format, std::string& error) {
    if (!root.IsObject()) {
        error = "the file is not a JSON object";
        return false;
    }
    const JsonValue* f = root.Find("format");
    if (f == nullptr || f->AsString() != format) {
        error = Format("not a {} file (\"format\" must be \"{}\")", format == kCurveFormat ? "curve" : "surface", format);
        return false;
    }
    const JsonValue* version = root.Find("version");
    const f64 number = version != nullptr ? version->AsNumber() : 0.0;
    if (number < 1.0 || number > static_cast<f64>(kCurveFormatVersion) || number != std::floor(number)) {
        error = Format("unsupported format version (this engine reads version {})", kCurveFormatVersion);
        return false;
    }
    return true;
}

JsonValue PointJson(const glm::dvec4& p) {
    JsonValue item = JsonValue::MakeArray();
    item.Append(p.x);
    item.Append(p.y);
    item.Append(p.z);
    if (p.w != 1.0) {
        item.Append(p.w);
    }
    return item;
}

JsonValue PointsJson(const std::vector<glm::dvec4>& points) {
    JsonValue list = JsonValue::MakeArray();
    for (const glm::dvec4& p : points) {
        list.Append(PointJson(p));
    }
    return list;
}

JsonValue KnotsJson(const std::vector<f64>& knots) {
    if (knots.empty()) {
        return nullptr;
    }
    JsonValue list = JsonValue::MakeArray();
    for (const f64 k : knots) {
        list.Append(k);
    }
    return list;
}

JsonValue InterpolatedJson(const std::vector<glm::dvec3>& points, Parametrization method) {
    JsonValue object = JsonValue::MakeObject();
    JsonValue list = JsonValue::MakeArray();
    for (const glm::dvec3& p : points) {
        list.Append(PointJson({p, 1.0}));
    }
    object.Set("points", std::move(list));
    object.Set("parametrization", ParametrizationName(method));
    return object;
}

template <typename T>
JsonValue PairJson(T u, T v) {
    JsonValue pair = JsonValue::MakeArray();
    pair.Append(u);
    pair.Append(v);
    return pair;
}

} // namespace

std::string_view CurveKindName(CurveKind kind) {
    switch (kind) {
    case CurveKind::Bezier: return "bezier";
    case CurveKind::BSpline: return "bspline";
    case CurveKind::Polyline: return "polyline";
    }
    return "bspline";
}

std::string_view SurfaceKindName(SurfaceKind kind) {
    return kind == SurfaceKind::Bezier ? "bezier" : "bspline";
}

std::string_view ParametrizationName(Parametrization method) {
    switch (method) {
    case Parametrization::Uniform: return "uniform";
    case Parametrization::ChordLength: return "chord";
    case Parametrization::Centripetal: return "centripetal";
    }
    return "centripetal";
}

CurveFileResult ParseCurveFile(std::string_view text) {
    CurveFileResult result;
    JsonValue root;
    if (!ParseJson(text, root, result.error)) {
        return result;
    }
    if (!CheckHeader(root, kCurveFormat, result.error)) {
        return result;
    }
    Reader r{root, {}, {}};
    r.WarnUnknown({"format", "version", "kind", "degree", "closed", "points", "knots", "samples", "interpolated"});
    CurveData& curve = result.curve;
    const std::string& kind = root.Find("kind") != nullptr ? root.Find("kind")->AsString() : std::string();
    if (kind == "bezier") {
        curve.kind = CurveKind::Bezier;
    } else if (kind == "bspline") {
        curve.kind = CurveKind::BSpline;
    } else if (kind == "polyline") {
        curve.kind = CurveKind::Polyline;
    } else {
        r.Fail("\"kind\" must be \"bezier\", \"bspline\" or \"polyline\"");
    }
    if (const JsonValue* v = root.Find("degree"); v != nullptr && !r.Failed()) {
        r.Unsigned(*v, "\"degree\"", curve.degree);
    }
    if (const JsonValue* v = root.Find("closed"); v != nullptr && !r.Failed()) {
        r.Bool(*v, "\"closed\"", curve.closed);
    }
    if (!r.Failed()) {
        r.Points(root.Find("points"), "points", kMaxCurvePoints, curve.points);
    }
    if (!r.Failed()) {
        r.Knots(root.Find("knots"), "knots", curve.knots);
    }
    if (const JsonValue* v = root.Find("samples"); v != nullptr && !r.Failed()) {
        r.Unsigned(*v, "\"samples\"", curve.samples);
    }
    if (const JsonValue* v = root.Find("interpolated"); v != nullptr && !v->IsNull() && !r.Failed()) {
        CurveInterpolation data;
        if (r.DataPoints(*v, kMaxCurvePoints, data.points, data.parametrization)) {
            curve.interpolated = std::move(data);
        }
    }
    if (r.Failed()) {
        result.error = r.error;
        return result;
    }
    result.warnings = std::move(r.warnings);
    result.ok = ValidateCurve(curve, result.error);
    return result;
}

SurfaceFileResult ParseSurfaceFile(std::string_view text) {
    SurfaceFileResult result;
    JsonValue root;
    if (!ParseJson(text, root, result.error)) {
        return result;
    }
    if (!CheckHeader(root, kSurfaceFormat, result.error)) {
        return result;
    }
    Reader r{root, {}, {}};
    r.WarnUnknown({"format", "version", "kind", "degree", "closed", "size", "points", "knots", "resolution", "interpolated"});
    SurfaceData& surface = result.surface;
    const std::string& kind = root.Find("kind") != nullptr ? root.Find("kind")->AsString() : std::string();
    if (kind == "bezier") {
        surface.kind = SurfaceKind::Bezier;
    } else if (kind == "bspline") {
        surface.kind = SurfaceKind::BSpline;
    } else {
        r.Fail("\"kind\" must be \"bezier\" or \"bspline\"");
    }
    auto readUnsigned = [&](std::string_view what) {
        return [&r, what](const JsonValue& v, u32& out) { return r.Unsigned(v, what, out); };
    };
    if (!r.Failed()) {
        r.Pair(root.Find("degree"), "degree", surface.degree, readUnsigned("\"degree\""));
    }
    if (!r.Failed()) {
        glm::bvec2 closed{false, false};
        r.Pair(root.Find("closed"), "closed", closed, [&r](const JsonValue& v, bool& out) { return r.Bool(v, "\"closed\"", out); });
        surface.closed = closed;
    }
    if (!r.Failed()) {
        if (root.Find("size") == nullptr) {
            r.Fail("\"size\" is missing");
        } else {
            r.Pair(root.Find("size"), "size", surface.size, readUnsigned("\"size\""));
        }
    }
    if (!r.Failed()) {
        r.Points(root.Find("points"), "points", kMaxSurfacePoints, surface.points);
    }
    if (!r.Failed()) {
        const JsonValue* knots = root.Find("knots");
        if (knots != nullptr && !knots->IsNull()) {
            if (!knots->IsArray() || knots->AsArray().size() != 2) {
                r.Fail("\"knots\" must be null or a pair [u, v]");
            } else {
                r.Knots(&knots->AsArray()[0], "knots u", surface.knotsU);
                if (!r.Failed()) {
                    r.Knots(&knots->AsArray()[1], "knots v", surface.knotsV);
                }
            }
        }
    }
    if (!r.Failed()) {
        r.Pair(root.Find("resolution"), "resolution", surface.resolution, readUnsigned("\"resolution\""));
    }
    if (const JsonValue* v = root.Find("interpolated"); v != nullptr && !v->IsNull() && !r.Failed()) {
        SurfaceInterpolation data;
        if (r.DataPoints(*v, kMaxSurfacePoints, data.points, data.parametrization)) {
            surface.interpolated = std::move(data);
        }
    }
    if (r.Failed()) {
        result.error = r.error;
        return result;
    }
    result.warnings = std::move(r.warnings);
    result.ok = ValidateSurface(surface, result.error);
    return result;
}

std::string WriteCurveFile(const CurveData& curve) {
    JsonValue root = JsonValue::MakeObject();
    root.Set("format", kCurveFormat);
    root.Set("version", kCurveFormatVersion);
    root.Set("kind", CurveKindName(curve.kind));
    root.Set("degree", CurveDegree(curve));
    root.Set("closed", curve.closed);
    root.Set("points", PointsJson(curve.points));
    root.Set("knots", KnotsJson(curve.knots));
    root.Set("samples", curve.samples);
    root.Set("interpolated", curve.interpolated ? InterpolatedJson(curve.interpolated->points, curve.interpolated->parametrization)
                                                : JsonValue(nullptr));
    return WriteJson(root) + "\n";
}

std::string WriteSurfaceFile(const SurfaceData& surface) {
    JsonValue root = JsonValue::MakeObject();
    const glm::uvec2 degree = SurfaceDegree(surface);
    root.Set("format", kSurfaceFormat);
    root.Set("version", kCurveFormatVersion);
    root.Set("kind", SurfaceKindName(surface.kind));
    root.Set("degree", PairJson(degree.x, degree.y));
    root.Set("closed", PairJson(static_cast<bool>(surface.closed.x), static_cast<bool>(surface.closed.y)));
    root.Set("size", PairJson(surface.size.x, surface.size.y));
    root.Set("points", PointsJson(surface.points));
    if (surface.knotsU.empty() && surface.knotsV.empty()) {
        root.Set("knots", nullptr);
    } else {
        JsonValue knots = JsonValue::MakeArray();
        knots.Append(KnotsJson(surface.knotsU));
        knots.Append(KnotsJson(surface.knotsV));
        root.Set("knots", std::move(knots));
    }
    root.Set("resolution", PairJson(surface.resolution.x, surface.resolution.y));
    root.Set("interpolated", surface.interpolated
                                 ? InterpolatedJson(surface.interpolated->points, surface.interpolated->parametrization)
                                 : JsonValue(nullptr));
    return WriteJson(root) + "\n";
}

} // namespace vt
