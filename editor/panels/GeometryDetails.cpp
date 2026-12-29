#include "panels/GeometryDetails.h"

#include <algorithm>
#include <cstdio>

#include <imgui.h>

#include "core/EditorTheme.h"
#include "core/Format.h"
#include "geometry/curves/CurveOps.h"
#include "scene/SceneComponents.h"

namespace vt::editor {
namespace {

const char* const kParametrizations[] = {"Uniform", "Chord length", "Centripetal"};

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
            Row("Spacing");
            int method = static_cast<int>(current.interpolated->parametrization);
            if (ImGui::Combo("##spacing", &method, kParametrizations, 3)) {
                CurveData data = current;
                const bool ok = SetParametrization(data, static_cast<Parametrization>(method), error);
                CommitCurve(context, curve, ok, std::move(data), error, "Change spacing");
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
