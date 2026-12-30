#include "panels/GeometryDetails.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <span>
#include <string>

#include <imgui.h>

#include "core/EditorTheme.h"
#include "core/Format.h"
#include "geometry/curves/CurveOps.h"
#include "geometry/curves/Interpolation.h"
#include "scene/SceneComponents.h"

namespace vt::editor {
namespace {

const char* const kParametrizations[] = {"Uniform", "Chord length", "Centripetal", "Foley-Nielson", "Arc length", "Manual"};
static_assert(std::size(kParametrizations) == kParametrizationCount);
// The methods that also make knots from a control polygon (not arc length or manual).
constexpr int kPolygonMethods = 4;

const char* CurveKindText(CurveKind kind) {
    switch (kind) {
    case CurveKind::Bezier: return "Bezier";
    case CurveKind::BSpline: return "B-spline";
    case CurveKind::Polyline: return "Polyline";
    }
    return "?";
}

void Row(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-1.0f);
}

bool BeginFields() {
    if (!ImGui::BeginTable("geometry", 2, ImGuiTableFlags_SizingStretchProp)) {
        return false;
    }
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, 96.0f * EditorTheme::Scale());
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

void Dim(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

const char* const kParametrizationHints[] = {
    "Equal parameter steps between the points.",
    "Steps proportional to the distances between the points.",
    ("Steps proportional to distance ^ exponent (0.5: centripetal; 0 is uniform, 1 chord length). Avoids loops "
     "and cusps at sharp turns."),
    "Chord length, enlarged where the points turn sharply (Foley and Nielson).",
    "Steps that follow the arc length of the curve (iterated; approximate, only a line is exact).",
    "Steps given by hand (relative values, one per segment)."};

// The rows of one spacing (method, exponent, manual intervals). `changed` is set when an edit should be
// committed; `continuous` when it is a drag (merged into one undo step).
void SpacingRows(const char* suffix, const ParameterSpacing& current, ParameterSpacing& edited, bool& changed,
                 bool& continuous) {
    const std::string label = std::string("Spacing") + suffix;
    Row(label.c_str());
    int method = static_cast<int>(current.method);
    const std::string comboId = std::string("##spacing") + suffix;
    if (ImGui::Combo(comboId.c_str(), &method, kParametrizations, static_cast<int>(kParametrizationCount))) {
        edited = ParameterSpacing(static_cast<Parametrization>(method));
        edited.exponent = current.exponent;
        changed = true;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", kParametrizationHints[static_cast<usize>(current.method)]);
    }
    if (current.method == Parametrization::Centripetal) {
        Row("Exponent");
        f32 exponent = static_cast<f32>(current.exponent);
        const std::string id = std::string("##exponent") + suffix;
        if (ImGui::SliderFloat(id.c_str(), &exponent, 0.0f, 1.0f, "%.2f")) {
            edited = current;
            edited.exponent = static_cast<f64>(std::clamp(exponent, 0.0f, 1.0f));
            changed = true;
            continuous = true;
        }
    }
    if (current.method == Parametrization::Manual) {
        Row("Intervals");
        const std::string id = std::string("intervals") + suffix;
        if (ImGui::TreeNode(id.c_str(), "%zu segments", current.intervals.size())) {
            for (usize i = 0; i < current.intervals.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                f32 value = static_cast<f32>(current.intervals[i]);
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::DragFloat("##interval", &value, 0.002f, 0.001f, 1000.0f, Format("{}: %.3f", i).c_str())) {
                    edited = current;
                    edited.intervals[i] = static_cast<f64>(std::max(value, 0.001f));
                    changed = true;
                    continuous = true;
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
    }
}

// The domain row: [a, b], committed when the field is left (or Enter).
bool DomainRow(const char* label, const glm::dvec2& current, glm::dvec2& edited) {
    Row(label);
    f32 values[2] = {static_cast<f32>(current.x), static_cast<f32>(current.y)};
    const std::string id = std::string("##") + label;
    ImGui::InputFloat2(id.c_str(), values, "%.3f");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("The parameter range [a, b] of the whole shape: the knots are mapped onto it, the shape "
                          "does not change. Game code uses arc length, so it is not affected.");
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        edited = glm::dvec2(values[0], values[1]);
        return edited != current;
    }
    return false;
}

// The data points' parameters in the domain, as one wrapped line of small mono text.
void ParameterList(const char* title, std::span<const f64> params, const glm::dvec2& domain) {
    if (ImGui::TreeNode(title, "%s (%zu)", title, params.size())) {
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
        std::string line;
        for (usize i = 0; i < params.size(); ++i) {
            line += Format("{:.4f}{}", domain.x + params[i] * (domain.y - domain.x), i + 1 < params.size() ? "  " : "");
        }
        ImGui::TextWrapped("%s", line.c_str());
        ImGui::PopFont();
        ImGui::TreePop();
    }
}

// The single selected point of this asset, if exactly one is selected.
std::optional<u32> SinglePoint(EditorContext& context, Entity entity, const GeometryTarget& target) {
    const PointSelection& points = context.Geometry()->Points();
    if (points.entity == entity && points.target == target && points.indices.size() == 1) {
        return points.indices.front();
    }
    return std::nullopt;
}

} // namespace

void GeometryDetails::Draw(EditorContext& context, Entity entity) {
    GeometryEditor* geometry = context.Geometry();
    if (geometry == nullptr) {
        return;
    }
    const std::optional<GeometryTarget> target = geometry->TargetOf(context.GetWorld(), entity);
    if (!target) {
        return;
    }
    const f32 scale = EditorTheme::Scale();
    ImGui::PushID("geometry");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Elevated);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::BorderBeam);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
    ImGui::BeginChild("card", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    EditorTheme::SectionTitle(target->kind == GeometryKind::Curve ? "Curve Asset" : "Surface Asset");
    if (const std::string* name = geometry->AssetName(*target)) {
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
        ImGui::TextWrapped("%s%s", name->c_str(), geometry->IsProjectAsset(*target) ? "" : " (built in, not saved)");
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    if (target->kind == GeometryKind::Curve) {
        DrawCurve(context, entity, target->id);
    } else {
        DrawSurface(context, target->id);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopID();
}

void GeometryDetails::CommitCurve(EditorContext& context, u32 curve, bool ok, CurveData data, const std::string& error,
                                  const char* name, bool continuous) {
    if (!ok) {
        context.SetStatus(Format("{}: {}", name, error));
        return;
    }
    if (auto command = context.Geometry()->MakeCurveEdit(curve, std::move(data), name, continuous)) {
        context.Execute(std::move(command));
    }
}

void GeometryDetails::CommitSurface(EditorContext& context, u32 surface, bool ok, SurfaceData data,
                                    const std::string& error, const char* name, bool continuous) {
    if (!ok) {
        context.SetStatus(Format("{}: {}", name, error));
        return;
    }
    if (auto command = context.Geometry()->MakeSurfaceEdit(surface, std::move(data), name, continuous)) {
        context.Execute(std::move(command));
    }
}

void GeometryDetails::DrawCurve(EditorContext& context, Entity entity, u32 curve) {
    GeometryEditor& geometry = *context.Geometry();
    const CurveData current = geometry.Library().Curve(curve)->data; // copy: edits below replace it
    const GeometryTarget target{GeometryKind::Curve, curve};
    const u32 count = static_cast<u32>(EditablePoints(current).size());
    std::string error;

    if (BeginFields()) {
        Row("Kind");
        ImGui::Text("%s, degree %u", CurveKindText(current.kind), CurveDegree(current));
        Row("Points");
        ImGui::Text("%u%s", count, current.interpolated ? " data points" : "");
        if (current.kind == CurveKind::BSpline) {
            Row("Degree");
            int degree = static_cast<int>(current.degree);
            if (ImGui::InputInt("##degree", &degree, 1, 1) && degree >= 1) {
                CurveData data = current;
                const bool ok = SetDegree(data, static_cast<u32>(degree), error);
                CommitCurve(context, curve, ok, std::move(data), error, "Change degree");
            }
        }
        if (current.kind != CurveKind::Bezier) {
            Row("Closed");
            bool closed = current.closed;
            if (ImGui::Checkbox("##closed", &closed)) {
                CurveData data = current;
                const bool ok = SetClosed(data, closed, error);
                CommitCurve(context, curve, ok, std::move(data), error, closed ? "Close curve" : "Open curve");
            }
        }
        Row("Samples");
        int samples = static_cast<int>(current.samples);
        if (ImGui::DragInt("##samples", &samples, 2.0f, static_cast<int>(kMinCurveSamples),
                           static_cast<int>(kMaxCurveSamples))) {
            CurveData data = current;
            data.samples = static_cast<u32>(std::clamp(samples, static_cast<int>(kMinCurveSamples),
                                                       static_cast<int>(kMaxCurveSamples)));
            CommitCurve(context, curve, true, std::move(data), error, "Edit samples", true);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            context.EndContinuousEdit();
        }
        if (current.interpolated) {
            ParameterSpacing edited;
            bool changed = false;
            bool continuous = false;
            SpacingRows("", current.interpolated->spacing, edited, changed, continuous);
            if (changed) {
                CurveData data = current;
                const bool ok = SetParametrization(data, edited, error);
                CommitCurve(context, curve, ok, std::move(data), error, "Change spacing", continuous);
            }
            if (continuous || ImGui::IsItemDeactivatedAfterEdit()) {
                context.EndContinuousEdit();
            }
        }
        if (current.kind != CurveKind::Polyline) {
            const NurbsCurve& nurbs = geometry.Library().Curve(curve)->nurbs;
            glm::dvec2 domain;
            if (DomainRow("Domain", glm::dvec2(nurbs.start, nurbs.end), domain)) {
                CurveData data = current;
                const bool ok = SetDomain(data, domain, error);
                CommitCurve(context, curve, ok, std::move(data), error, "Change domain");
            }
        }
        // The selected point.
        if (const std::optional<u32> point = SinglePoint(context, entity, target)) {
            const glm::dvec3 position = EditablePoints(current)[*point];
            Row(Format("Point {}", *point).c_str());
            glm::vec3 edited(position);
            if (ImGui::DragFloat3("##point", &edited.x, 0.02f)) {
                CurveData data = current;
                const u32 indices[] = {*point};
                const bool ok = MovePoints(data, indices, glm::dvec3(edited) - position, error);
                CommitCurve(context, curve, ok, std::move(data), error, "Move point", true);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                context.EndContinuousEdit();
            }
            if (!current.interpolated) {
                Row("Weight");
                f32 weight = static_cast<f32>(current.points[*point].w);
                if (ImGui::DragFloat("##weight", &weight, 0.01f, 0.01f, 100.0f, "%.3f")) {
                    CurveData data = current;
                    const bool ok = SetWeight(data, *point, static_cast<f64>(std::max(weight, 0.01f)), error);
                    CommitCurve(context, curve, ok, std::move(data), error, "Edit weight", true);
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    context.EndContinuousEdit();
                }
            }
        }
        ImGui::EndTable();
    }

    // Point operations (on the selected point).
    if (const std::optional<u32> point = SinglePoint(context, entity, target)) {
        if (ImGui::Button("Insert point after")) {
            CurveData data = current;
            const bool ok = InsertPoint(data, *point, error);
            CommitCurve(context, curve, ok, std::move(data), error, "Insert point");
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete point")) {
            CurveData data = current;
            const bool ok = DeletePoint(data, *point, error);
            if (ok) {
                geometry.ClearPoints();
            }
            CommitCurve(context, curve, ok, std::move(data), error, "Delete point");
        }
    } else {
        Dim("Click a control point in the viewport to move it (Shift adds more).");
    }

    // Shape operations.
    ImGui::Spacing();
    if (current.interpolated) {
        if (ImGui::Button("Bake control points")) {
            CurveData data = current;
            const bool ok = BakeControlPoints(data, error);
            CommitCurve(context, curve, ok, std::move(data), error, "Bake control points");
        }
    } else if (current.kind != CurveKind::Polyline) {
        if (ImGui::Button("Interpolate through points")) {
            CurveData data = current;
            const bool ok = MakeInterpolating(data, Parametrization::Centripetal, error);
            geometry.ClearPoints();
            CommitCurve(context, curve, ok, std::move(data), error, "Interpolate");
        }
    }
    if (current.kind == CurveKind::Bezier) {
        ImGui::SameLine();
        if (ImGui::Button("Elevate degree")) {
            CurveData data = current;
            const bool ok = ElevateBezier(data, error);
            geometry.ClearPoints();
            CommitCurve(context, curve, ok, std::move(data), error, "Elevate degree");
        }
        ImGui::SameLine();
        if (ImGui::Button("Reduce degree")) {
            CurveData data = current;
            f64 deviation = 0.0;
            const bool ok = ReduceBezier(data, deviation, error);
            geometry.ClearPoints();
            CommitCurve(context, curve, ok, std::move(data), error, "Reduce degree");
            if (ok) {
                context.SetStatus(Format("Degree reduced (deviation {:.4f})", deviation));
            }
        }
    }
    if (current.kind != CurveKind::Polyline && !current.closed && !current.interpolated) {
        ImGui::SetNextItemWidth(120.0f * EditorTheme::Scale());
        ImGui::SliderFloat("t", &m_parameter, 0.01f, 0.99f, "%.2f");
        ImGui::SameLine();
        if (ImGui::Button("Split")) {
            CurveData first;
            CurveData second;
            const bool ok = current.kind == CurveKind::Bezier ? SplitBezier(current, static_cast<f64>(m_parameter), first, second, error)
                                                              : SplitBSpline(current, static_cast<f64>(m_parameter), first, second, error);
            if (ok && current.domain) {
                // A set domain: the halves keep their part of it (t is in the knots' own range).
                CurveData raw = current;
                raw.domain.reset();
                const NurbsCurve own = BuildNurbsCurve(raw);
                const glm::dvec2 d = *current.domain;
                const f64 cut = d.x + (static_cast<f64>(m_parameter) - own.start) / (own.end - own.start) * (d.y - d.x);
                first.domain = glm::dvec2(d.x, cut);
                second.domain = glm::dvec2(cut, d.y);
            }
            if (!ok) {
                context.SetStatus("Split: " + error);
            } else if (const u32 other = geometry.CreateCurve(second); other == 0) {
                context.SetStatus("Split: the second part could not be created");
            } else {
                geometry.ClearPoints();
                CommitCurve(context, curve, true, std::move(first), error, "Split curve");
                World& world = context.GetWorld();
                const CurveRenderer renderer = *world.Get<CurveRenderer>(entity);
                const LocalTransform* local = world.Get<LocalTransform>(entity);
                context.CreateCurveEntity(other, "Split Curve", renderer, ParentOf(world, entity),
                                          local ? *local : LocalTransform{});
            }
        }
        if (current.kind == CurveKind::BSpline) {
            ImGui::SameLine();
            if (ImGui::Button("Insert knot")) {
                CurveData data = current;
                const bool ok = InsertKnot(data, static_cast<f64>(m_parameter), error);
                geometry.ClearPoints();
                CommitCurve(context, curve, ok, std::move(data), error, "Insert knot");
            }
        }
    }
    // Parametrization (docs/CurvesAndSurfaces.md 12.1).
    if (current.interpolated) {
        std::vector<f64> params;
        std::string ignored;
        if (InterpolatedParameters(current, params, ignored)) {
            const NurbsCurve& nurbs = geometry.Library().Curve(curve)->nurbs;
            ParameterList("Parameters", params, glm::dvec2(nurbs.start, nurbs.end));
        }
    } else if (current.kind == CurveKind::BSpline) {
        ImGui::SetNextItemWidth(130.0f * EditorTheme::Scale());
        ImGui::Combo("##polygon", &m_polygonMethod, kParametrizations, kPolygonMethods);
        ImGui::SameLine();
        if (ImGui::Button("Knots from control polygon")) {
            CurveData data = current;
            const bool ok = KnotsFromControlPolygon(data, static_cast<Parametrization>(m_polygonMethod), error);
            CommitCurve(context, curve, ok, std::move(data), error, "Knots from control polygon");
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("Knot intervals from the control polygon's segments (the chosen method applied to the "
                              "control points), instead of uniform knots.");
        }
    }
    if (current.kind != CurveKind::Polyline) {
        if (m_resampleCount < 2) {
            m_resampleCount = static_cast<int>(EditablePoints(current).size());
        }
        ImGui::SetNextItemWidth(90.0f * EditorTheme::Scale());
        ImGui::InputInt("##resample", &m_resampleCount, 1, 4);
        m_resampleCount = std::clamp(m_resampleCount, 2, static_cast<int>(kMaxCurvePoints));
        ImGui::SameLine();
        if (ImGui::Button("Resample by arc length")) {
            CurveData data = current;
            const bool ok = ResampleByArcLength(data, static_cast<u32>(m_resampleCount), error);
            geometry.ClearPoints();
            CommitCurve(context, curve, ok, std::move(data), error, "Resample by arc length");
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("Reparametrize by arc length: this many points evenly spaced along the curve become "
                              "the data points of a new interpolated curve (the shape changes slightly).");
        }
    }
    if (current.kind == CurveKind::BSpline && !current.knots.empty()) {
        if (!current.interpolated && ImGui::Button("Uniform knots")) {
            CurveData data = current;
            const bool ok = MakeUniformKnots(data, error);
            CommitCurve(context, curve, ok, std::move(data), error, "Uniform knots");
        }
        if (ImGui::TreeNode("knots", "Knots (%zu)", current.knots.size())) {
            ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
            std::string line;
            for (usize i = 0; i < current.knots.size(); ++i) {
                line += Format("{:.4f}{}", current.knots[i], i + 1 < current.knots.size() ? "  " : "");
            }
            ImGui::TextWrapped("%s", line.c_str());
            ImGui::PopFont();
            ImGui::TreePop();
        }
    }
}

void GeometryDetails::DrawSurface(EditorContext& context, u32 surface) {
    GeometryEditor& geometry = *context.Geometry();
    const SurfaceData current = geometry.Library().Surface(surface)->data;
    const GeometryTarget target{GeometryKind::Surface, surface};
    std::string error;
    if (BeginFields()) {
        Row("Kind");
        const glm::uvec2 degree = SurfaceDegree(current);
        ImGui::Text("%s, degree %u x %u", current.kind == SurfaceKind::Bezier ? "Bezier" : "B-spline", degree.x, degree.y);
        Row("Points");
        ImGui::Text("%u x %u%s", current.size.x, current.size.y, current.interpolated ? " data points" : "");
        if (current.kind == SurfaceKind::BSpline) {
            Row("Degree");
            int values[2] = {static_cast<int>(current.degree.x), static_cast<int>(current.degree.y)};
            if (ImGui::InputInt2("##degree", values, ImGuiInputTextFlags_EnterReturnsTrue) && values[0] >= 1 &&
                values[1] >= 1) {
                SurfaceData data = current;
                const bool ok = SetDegree(data, glm::uvec2(values[0], values[1]), error);
                CommitSurface(context, surface, ok, std::move(data), error, "Change degree");
            }
        }
        Row("Resolution");
        int resolution[2] = {static_cast<int>(current.resolution.x), static_cast<int>(current.resolution.y)};
        if (ImGui::DragInt2("##resolution", resolution, 0.5f, static_cast<int>(kMinSurfaceResolution),
                            static_cast<int>(kMaxSurfaceResolution))) {
            SurfaceData data = current;
            data.resolution = glm::clamp(glm::uvec2(std::max(resolution[0], 0), std::max(resolution[1], 0)),
                                         glm::uvec2(kMinSurfaceResolution), glm::uvec2(kMaxSurfaceResolution));
            CommitSurface(context, surface, true, std::move(data), error, "Edit resolution", true);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            context.EndContinuousEdit();
        }
        // Parametrization per direction (docs/CurvesAndSurfaces.md 12.2).
        for (int axis = 0; axis < 2; ++axis) {
            ImGui::PushID(axis);
            const char* suffix = axis == 0 ? " u" : " v";
            if (current.interpolated) {
                ParameterSpacing edited;
                bool changed = false;
                bool continuous = false;
                SpacingRows(suffix, current.interpolated->spacing[static_cast<usize>(axis)], edited, changed, continuous);
                if (changed) {
                    SurfaceData data = current;
                    const bool ok = SetParametrization(data, axis, edited, error);
                    CommitSurface(context, surface, ok, std::move(data), error, "Change spacing", continuous);
                }
                if (continuous) {
                    context.EndContinuousEdit();
                }
            }
            const NurbsSurface& nurbs = geometry.Library().Surface(surface)->nurbs;
            glm::dvec2 domain;
            if (DomainRow(axis == 0 ? "Domain u" : "Domain v", glm::dvec2(nurbs.start[axis], nurbs.end[axis]), domain)) {
                SurfaceData data = current;
                const bool ok = SetDomain(data, axis, domain, error);
                CommitSurface(context, surface, ok, std::move(data), error, "Change domain");
            }
            ImGui::PopID();
        }
        const PointSelection& points = geometry.Points();
        if (points.target == target && points.indices.size() == 1) {
            const u32 point = points.indices.front();
            const glm::dvec3 position = EditablePoints(current)[point];
            Row(Format("Point {},{}", point % current.size.x, point / current.size.x).c_str());
            glm::vec3 edited(position);
            if (ImGui::DragFloat3("##point", &edited.x, 0.02f)) {
                SurfaceData data = current;
                const u32 indices[] = {point};
                const bool ok = MovePoints(data, indices, glm::dvec3(edited) - position, error);
                CommitSurface(context, surface, ok, std::move(data), error, "Move point", true);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                context.EndContinuousEdit();
            }
            if (!current.interpolated) {
                Row("Weight");
                f32 weight = static_cast<f32>(current.points[point].w);
                if (ImGui::DragFloat("##weight", &weight, 0.01f, 0.01f, 100.0f, "%.3f")) {
                    SurfaceData data = current;
                    const bool ok = SetWeight(data, point, static_cast<f64>(std::max(weight, 0.01f)), error);
                    CommitSurface(context, surface, ok, std::move(data), error, "Edit weight", true);
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    context.EndContinuousEdit();
                }
            }
        }
        ImGui::EndTable();
    }
    if (current.interpolated) {
        if (ImGui::Button("Bake control points")) {
            SurfaceData data = current;
            const bool ok = BakeControlPoints(data, error);
            CommitSurface(context, surface, ok, std::move(data), error, "Bake control points");
        }
    } else if (ImGui::Button("Interpolate through points")) {
        SurfaceData data = current;
        const bool ok = MakeInterpolating(data, Parametrization::ChordLength, error);
        CommitSurface(context, surface, ok, std::move(data), error, "Interpolate");
    }
    if (geometry.Points().indices.empty()) {
        Dim("Click a control point in the viewport to move it (Shift adds more).");
    }
}

} // namespace vt::editor
