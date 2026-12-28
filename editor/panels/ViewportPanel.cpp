#include "panels/ViewportPanel.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/type_ptr.hpp>
#include <ImGuizmo.h>

#include "core/EditorTheme.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

namespace {

const char* DebugModeName(RenderDebugMode mode) {
    switch (mode) {
    case RenderDebugMode::None: return "Lit";
    case RenderDebugMode::ReliefSteps: return "Relief steps";
    case RenderDebugMode::ReliefHeight: return "Relief height";
    case RenderDebugMode::ReliefCone: return "Relief cones";
    case RenderDebugMode::LightCount: return "Lights per cluster";
    }
    return "Lit";
}

// A HUD pill: a small overlay window in a corner of the viewport (surface @ 88 %, beam-tinted border).
bool BeginPill(const char* id, ImVec2 position, ImVec2 pivot) {
    const f32 s = EditorTheme::Scale();
    ImGui::SetNextWindowPos(position, ImGuiCond_Always, pivot);
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::BorderBeam);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * s, 4.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * s, 4.0f * s));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking;
    const bool open = ImGui::Begin(id, nullptr, flags);
    return open;
}

void EndPill() {
    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor();
}

} // namespace

void ViewportPanel::OnEvent(EditorContext& context, const EditorEvent& event) {
    if (const auto* focus = std::get_if<FocusEntityEvent>(&event)) {
        if (context.GetWorld().IsAlive(focus->entity)) {
            const auto [center, radius] = context.Bounds(focus->entity);
            context.Camera().Frame(center, radius);
        }
    }
}

std::optional<ImVec2> ViewportPanel::Project(glm::vec3 world) const {
    const glm::vec4 clip = m_projection * m_view * glm::vec4(world, 1.0f);
    if (clip.w <= 1e-4f) {
        return std::nullopt;
    }
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    return ImVec2(m_origin.x + (ndc.x * 0.5f + 0.5f) * m_size.x, m_origin.y + (0.5f - ndc.y * 0.5f) * m_size.y);
}

void ViewportPanel::OnGui(EditorContext& context) {
    const ImVec2 available = ImGui::GetContentRegionAvail();
    m_origin = ImGui::GetCursorScreenPos();
    m_size = ImVec2(std::max(available.x, 1.0f), std::max(available.y, 1.0f));
    const f32 aspect = m_size.x / m_size.y;
    m_view = context.Camera().View();
    m_projection = context.Camera().Projection(aspect);

    IViewportRenderer* renderer = context.Viewport();
    if (renderer != nullptr) {
        renderer->SetSize(static_cast<u32>(m_size.x), static_cast<u32>(m_size.y));
    }
    const ImTextureID texture = renderer != nullptr ? renderer->Texture() : ImTextureID{};
    if (texture != ImTextureID{}) {
        ImGui::Image(ImTextureRef(texture), m_size);
    } else {
        ImGui::Dummy(m_size);
        ImGui::GetWindowDrawList()->AddRectFilled(m_origin, ImVec2(m_origin.x + m_size.x, m_origin.y + m_size.y), Palette::Bg);
    }
    // The image is the interaction surface: hovered = this window and no popup/overlay above it.
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_None) && ImGui::IsItemHovered();
    // Content Browser drops land at the orbit pivot (in front of the camera).
    context.AcceptAssetDrop(kNullEntity, context.Camera().Pivot());

    HandleCamera(context, hovered);
    if (context.ShowLightIcons()) {
        DrawLightIcons(context);
    }
    DrawGizmo(context);
    HandleSelection(context, hovered);
    DrawHud(context);
}

void ViewportPanel::HandleCamera(EditorContext& context, bool hovered) {
    ImGuiIO& io = ImGui::GetIO();
    EditorCamera& camera = context.Camera();
    const ImVec2 delta = io.MouseDelta;

    // Fly while the right button is held (started over the viewport).
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        m_flying = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        m_flying = false;
    }
    m_cameraMoving = false;
    if (m_flying) {
        glm::vec3 move(0.0f);
        move.x = static_cast<f32>(ImGui::IsKeyDown(ImGuiKey_D)) - static_cast<f32>(ImGui::IsKeyDown(ImGuiKey_A));
        move.y = static_cast<f32>(ImGui::IsKeyDown(ImGuiKey_E)) - static_cast<f32>(ImGui::IsKeyDown(ImGuiKey_Q));
        move.z = static_cast<f32>(ImGui::IsKeyDown(ImGuiKey_W)) - static_cast<f32>(ImGui::IsKeyDown(ImGuiKey_S));
        const bool moving = move != glm::vec3(0.0f);
        if (moving || delta.x != 0.0f || delta.y != 0.0f) {
            camera.Fly({delta.x, delta.y}, move, io.DeltaTime, io.KeyShift);
        }
        if (io.MouseWheel != 0.0f) {
            camera.AdjustSpeed(-io.MouseWheel);
            context.SetStatus("Camera speed " + std::to_string(static_cast<int>(camera.Speed() * 10.0f) / 10.0f).substr(0, 5));
        }
        m_cameraMoving = moving; // keys held: keep redrawing for a smooth flight
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        return;
    }
    if (!hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !(io.KeyAlt && ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
        return;
    }
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) && (delta.x != 0.0f || delta.y != 0.0f)) {
        camera.Pan({delta.x, delta.y}, m_size.y);
    } else if (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) && (delta.x != 0.0f || delta.y != 0.0f)) {
        camera.Orbit({delta.x, delta.y});
    }
    if (hovered && io.MouseWheel != 0.0f) {
        camera.Dolly(io.MouseWheel);
    }
    // Tool shortcuts (Unreal/Unity style) while the mouse is over the viewport.
    if (hovered && !io.WantTextInput && !io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) {
            context.SetTool(GizmoTool::Select);
        } else if (ImGui::IsKeyPressed(ImGuiKey_W, false)) {
            context.SetTool(GizmoTool::Move);
        } else if (ImGui::IsKeyPressed(ImGuiKey_E, false)) {
            context.SetTool(GizmoTool::Rotate);
        } else if (ImGui::IsKeyPressed(ImGuiKey_R, false)) {
            context.SetTool(GizmoTool::Scale);
        } else if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            context.FocusSelection();
        }
    }
}

Entity ViewportPanel::LightIconAt(EditorContext& context, ImVec2 mouse) const {
    if (!context.ShowLightIcons()) {
        return kNullEntity;
    }
    const f32 radius = 9.0f * EditorTheme::Scale();
    Entity best;
    f32 bestDistance = radius * radius;
    World& world = context.GetWorld();
    world.Select<const Light>().EachWithEntity([&](Entity e, const Light&) {
        const std::optional<ImVec2> p = Project(glm::vec3(WorldMatrix(world, e)[3]));
        if (!p) {
            return;
        }
        const f32 dx = p->x - mouse.x;
        const f32 dy = p->y - mouse.y;
        if (dx * dx + dy * dy <= bestDistance) {
            bestDistance = dx * dx + dy * dy;
            best = e;
        }
    });
    return best;
}

void ViewportPanel::HandleSelection(EditorContext& context, bool hovered) {
    ImGuiIO& io = ImGui::GetIO();
    IViewportRenderer* renderer = context.Viewport();
    // A finished GPU pick.
    if (renderer != nullptr && m_pickPending) {
        if (const std::optional<Entity> picked = renderer->TakePickResult()) {
            m_pickPending = false;
            Entity target = *picked;
            if (!context.GetWorld().IsAlive(target)) {
                target = kNullEntity;
            }
            if (m_pickToggle) {
                context.GetSelection().Toggle(target);
            } else if (m_pickAdditive) {
                context.GetSelection().Add(target);
            } else {
                context.GetSelection().Set(target);
            }
        }
    }
    const bool gizmoBusy = ImGuizmo::IsUsing() || ImGuizmo::IsOver();
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && !gizmoBusy) {
        m_pressed = true;
        m_pressPosition = io.MousePos;
    }
    if (m_pressed && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        m_pressed = false;
        const f32 dx = io.MousePos.x - m_pressPosition.x;
        const f32 dy = io.MousePos.y - m_pressPosition.y;
        if (dx * dx + dy * dy > 16.0f || !hovered) {
            return; // a drag, not a click
        }
        m_pickToggle = io.KeyCtrl || io.KeySuper;
        m_pickAdditive = io.KeyShift;
        if (const Entity light = LightIconAt(context, io.MousePos); !light.IsNull()) {
            if (m_pickToggle) {
                context.GetSelection().Toggle(light);
            } else if (m_pickAdditive) {
                context.GetSelection().Add(light);
            } else {
                context.GetSelection().Set(light);
            }
            return;
        }
        if (renderer != nullptr) {
            const u32 x = static_cast<u32>(std::clamp(io.MousePos.x - m_origin.x, 0.0f, m_size.x - 1.0f));
            const u32 y = static_cast<u32>(std::clamp(io.MousePos.y - m_origin.y, 0.0f, m_size.y - 1.0f));
            renderer->RequestPick(x, y);
            m_pickPending = true;
        }
    }
}

void ViewportPanel::DrawGizmo(EditorContext& context) {
    World& world = context.GetWorld();
    const Entity entity = context.GetSelection().Primary();
    const bool usable = world.IsAlive(entity) && world.Has<LocalTransform>(entity) && context.Tool() != GizmoTool::Select;
    ImGuizmo::SetOrthographic(false);
    ImGuizmo::SetDrawlist(ImGui::GetWindowDrawList());
    ImGuizmo::SetRect(m_origin.x, m_origin.y, m_size.x, m_size.y);
    if (!usable) {
        if (m_gizmoWasUsing) {
            context.EndContinuousEdit();
            m_gizmoWasUsing = false;
        }
        return;
    }
    ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
    if (context.Tool() == GizmoTool::Rotate) {
        operation = ImGuizmo::ROTATE;
    } else if (context.Tool() == GizmoTool::Scale) {
        operation = ImGuizmo::SCALE;
    }
    // Scaling is always along the local axes.
    const ImGuizmo::MODE mode =
        context.Space() == GizmoSpace::Local || operation == ImGuizmo::SCALE ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
    glm::mat4 matrix = WorldMatrix(world, entity);
    const bool snap = ImGui::GetIO().KeyCtrl;
    const f32 snapValues[3] = {operation == ImGuizmo::ROTATE ? 15.0f : (operation == ImGuizmo::SCALE ? 0.1f : 0.5f),
                               operation == ImGuizmo::ROTATE ? 15.0f : (operation == ImGuizmo::SCALE ? 0.1f : 0.5f),
                               operation == ImGuizmo::ROTATE ? 15.0f : (operation == ImGuizmo::SCALE ? 0.1f : 0.5f)};
    ImGuizmo::PushID(static_cast<int>(entity.index));
    const bool changed = ImGuizmo::Manipulate(glm::value_ptr(m_view), glm::value_ptr(m_projection), operation, mode,
                                              glm::value_ptr(matrix), nullptr, snap ? snapValues : nullptr);
    ImGuizmo::PopID();
    if (changed) {
        const LocalTransform local = LocalForWorld(world, ParentOf(world, entity), matrix);
        static const char* const kNames[] = {"Select", "Move", "Rotate", "Scale"};
        context.EditComponent(entity, local, true, kNames[static_cast<u32>(context.Tool())]);
    }
    const bool using_ = ImGuizmo::IsUsing();
    if (m_gizmoWasUsing && !using_) {
        context.EndContinuousEdit(); // the drag ended: the next drag is a new undo step
    }
    m_gizmoWasUsing = using_;
}

void ViewportPanel::DrawLightIcons(EditorContext& context) {
    World& world = context.GetWorld();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(m_origin, ImVec2(m_origin.x + m_size.x, m_origin.y + m_size.y), true);
    const f32 s = EditorTheme::Scale();
    world.Select<const Light>().EachWithEntity([&](Entity e, const Light& light) {
        const glm::mat4 matrix = WorldMatrix(world, e);
        const std::optional<ImVec2> p = Project(glm::vec3(matrix[3]));
        if (!p) {
            return;
        }
        const bool selected = context.GetSelection().Contains(e);
        const ImU32 color = ImGui::ColorConvertFloat4ToU32(
            ImVec4(std::min(light.color.r, 1.0f), std::min(light.color.g, 1.0f), std::min(light.color.b, 1.0f), 1.0f));
        const f32 r = 6.0f * s;
        draw->AddCircleFilled(*p, r + 2.0f * s, selected ? Palette::Beam : Palette::Rgb(0x0b0d12, 200));
        draw->AddCircleFilled(*p, r, color);
        if (light.type != static_cast<u32>(LightType::Point)) {
            // Direction: the node's -Z axis.
            const glm::vec3 direction = -glm::normalize(glm::vec3(matrix[2]));
            if (const std::optional<ImVec2> q = Project(glm::vec3(matrix[3]) + direction * 1.5f)) {
                draw->AddLine(*p, *q, selected ? Palette::Beam : color, 2.0f * s);
            }
        }
        if (light.type == static_cast<u32>(LightType::Directional)) {
            draw->AddCircle(*p, r + 5.0f * s, color, 0, 1.0f * s); // sun ring
        }
    });
    draw->PopClipRect();
}

void ViewportPanel::DrawHud(EditorContext& context) {
    const f32 s = EditorTheme::Scale();
    const f32 margin = 8.0f * s;
    ImGui::PushFont(EditorTheme::Fonts().ui, FontSize::Small);

    // Top left: tools and gizmo space.
    if (BeginPill("##hud_tools", ImVec2(m_origin.x + margin, m_origin.y + margin), ImVec2(0, 0))) {
        struct ToolEntry {
            const char* label;
            const char* hint;
            GizmoTool tool;
        };
        static const ToolEntry kTools[] = {{"Select", "Q", GizmoTool::Select},
                                           {"Move", "W", GizmoTool::Move},
                                           {"Rotate", "E", GizmoTool::Rotate},
                                           {"Scale", "R", GizmoTool::Scale}};
        for (const ToolEntry& entry : kTools) {
            if (EditorTheme::ToolButton(entry.label, context.Tool() == entry.tool)) {
                context.SetTool(entry.tool);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s (%s)", entry.label, entry.hint);
            }
            ImGui::SameLine();
        }
        const bool local = context.Space() == GizmoSpace::Local;
        if (EditorTheme::ToolButton(local ? "Local" : "World", false)) {
            context.SetSpace(local ? GizmoSpace::World : GizmoSpace::Local);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Gizmo space (Ctrl while dragging snaps)");
        }
    }
    EndPill();

    // Top right: view options.
    if (BeginPill("##hud_view", ImVec2(m_origin.x + m_size.x - margin, m_origin.y + margin), ImVec2(1, 0))) {
        ImGui::SetNextItemWidth(130.0f * s);
        if (ImGui::BeginCombo("##debug", DebugModeName(context.DebugMode()))) {
            for (u32 i = 0; i <= static_cast<u32>(RenderDebugMode::LightCount); ++i) {
                const auto mode = static_cast<RenderDebugMode>(i);
                if (ImGui::Selectable(DebugModeName(mode), mode == context.DebugMode())) {
                    context.SetDebugMode(mode);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        bool grid = context.ShowGrid();
        if (EditorTheme::ToolButton("Grid", grid)) {
            context.SetShowGrid(!grid);
        }
        ImGui::SameLine();
        bool icons = context.ShowLightIcons();
        if (EditorTheme::ToolButton("Lights", icons)) {
            context.SetShowLightIcons(!icons);
        }
    }
    EndPill();

    // Bottom left: projection, backend, statistics.
    IViewportRenderer* renderer = context.Viewport();
    if (BeginPill("##hud_stats", ImVec2(m_origin.x + margin, m_origin.y + m_size.y - margin), ImVec2(0, 1))) {
        ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Micro);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
        const std::string_view backend = renderer != nullptr ? renderer->BackendName() : std::string_view("none");
        // Frame rate only while playing: the editor redraws on demand, so an average would be meaningless.
        if (context.Mode() == EditorMode::Play) {
            ImGui::Text("Perspective · %.*s · %.0f fps", static_cast<int>(backend.size()), backend.data(),
                        static_cast<double>(ImGui::GetIO().Framerate));
        } else {
            ImGui::Text("Perspective · %.*s · on demand", static_cast<int>(backend.size()), backend.data());
        }
        if (renderer != nullptr) {
            const std::optional<u32> visible = renderer->VisibleCount();
            ImGui::SameLine();
            if (visible) {
                ImGui::Text("· %u / %u visible", *visible, renderer->RenderableCount());
            } else {
                ImGui::Text("· %u renderables", renderer->RenderableCount());
            }
        }
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    EndPill();
    ImGui::PopFont();
}

} // namespace vt::editor
