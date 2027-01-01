#include "panels/ViewportPanel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <glm/gtc/type_ptr.hpp>
#include <ImGuizmo.h>

#include "core/EditorTheme.h"
#include "core/IconsVerteron.h"
#include "physics/PhysicsComponents.h"
#include "platform/PlatformServices.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

namespace {

// Hidden from drawing in the current mode (Visibility): Edit mode follows the Outliner's eye, Play the game.
bool HiddenNow(EditorContext& context, Entity e) {
    const VisibilityView view = context.Mode() == EditorMode::Edit ? VisibilityView::Editor : VisibilityView::Game;
    return IsHidden(context.GetWorld().GetConst<Visibility>(e), view);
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
    // In the game view the image comes from the scene's camera: gizmos, icons and picking use its matrices.
    if (context.GameViewActive()) {
        const ActiveCamera& game = *context.GameCamera();
        const CameraView view = MakeCameraView(game.camera, game.world, aspect);
        m_view = view.view;
        m_projection = view.projection;
    } else {
        m_view = context.Camera().View();
        m_projection = context.Camera().Projection(aspect);
    }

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
    // The game's input: while playing only when the game has the focus. A click on the image returns it.
    EditorContext::GameMouse& mouse = context.GetGameMouse();
    const bool playing = context.Mode() == EditorMode::Play;
    if (playing && !mouse.focused && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        mouse.focused = true;
        m_focusClick = true;
        context.SetStatus("The game has the mouse and keyboard: Shift+Esc gives them back");
    }
    if (m_focusClick && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_focusClick = false;
    }
    const bool gameInput = !playing || (mouse.focused && !m_focusClick);
    if (playing && !mouse.focused) {
        const char* hint = "Click to return to the game";
        const ImVec2 size = ImGui::CalcTextSize(hint);
        const f32 s = EditorTheme::Scale();
        const ImVec2 at(m_origin.x + (m_size.x - size.x) * 0.5f, m_origin.y + 16.0f * s);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(ImVec2(at.x - 12.0f * s, at.y - 6.0f * s), ImVec2(at.x + size.x + 12.0f * s, at.y + size.y + 6.0f * s),
                           Palette::Rgb(0x0b0d12, 220), 6.0f * s);
        draw->AddText(at, Palette::Text, hint);
    } else if (playing && !platform::IsPointerLocked()) {
        // The game has the input but not the pointer (e.g. its menu after Escape): say how the editor gets it back.
        const char* hint = "Shift+Esc: mouse and keyboard to the editor";
        const ImVec2 size = ImGui::CalcTextSize(hint);
        const f32 s = EditorTheme::Scale();
        const ImVec2 at(m_origin.x + m_size.x - size.x - 10.0f * s, m_origin.y + m_size.y - size.y - 8.0f * s);
        ImGui::GetWindowDrawList()->AddText(at, Palette::Rgb(0x9aa3b2, 170), hint);
    }
    // The game UI's pointer, in the viewport image's pixels (the image is drawn 1:1).
    UiPointer pointer;
    pointer.position = glm::vec2(ImGui::GetIO().MousePos.x - m_origin.x, ImGui::GetIO().MousePos.y - m_origin.y);
    pointer.inside = hovered && gameInput;
    pointer.down = gameInput && ImGui::IsMouseDown(ImGuiMouseButton_Left) && (hovered || context.GameUiPointer().down);
    context.SetGameUiPointer(pointer);
    // The game's mouse (read by the game code in the next frame): a button stays held while it is held after a
    // press over the image; the wheel counts over the image (ImGui: positive up; the game: positive down).
    mouse.position = pointer.position;
    mouse.inside = hovered && gameInput;
    const ImGuiMouseButton buttons[3] = {ImGuiMouseButton_Left, ImGuiMouseButton_Right, ImGuiMouseButton_Middle};
    for (int b = 0; b < 3; ++b) {
        mouse.buttons[b] = gameInput && ImGui::IsMouseDown(buttons[b]) && (hovered || mouse.buttons[b]);
    }
    if (hovered && gameInput) {
        mouse.wheel -= ImGui::GetIO().MouseWheel;
    }
    // Content Browser drops land at the orbit pivot (in front of the camera).
    context.AcceptAssetDrop(kNullEntity, context.Camera().Pivot());

    if (!context.GameViewActive()) {
        HandleCamera(context, hovered); // the game camera is the game's to move
    }
    if (context.ShowLightIcons()) {
        DrawColliders(context);
        DrawSceneIcons(context);
    }
    DrawControlPoints(context);
    if (!DrawPointGizmo(context)) {
        DrawGizmo(context);
    }
    HandleSelection(context, hovered);
    DrawHud(context);
}

void ViewportPanel::HandleCamera(EditorContext& context, bool hovered) {
    ImGuiIO& io = ImGui::GetIO();
    EditorCamera& camera = context.Camera();
    const ImVec2 delta = io.MouseDelta;
    const bool mouseMoved = delta.x != 0.0f || delta.y != 0.0f;

    // Right button: look around; Shift + right button: pan (drags started over the viewport).
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        m_rightDrag = io.KeyShift ? RightDrag::Pan : RightDrag::Look;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        m_rightDrag = RightDrag::None;
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        m_middlePan = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        m_middlePan = false;
    }
    if (m_rightDrag == RightDrag::Look && mouseMoved) {
        camera.Look({delta.x, delta.y});
    }
    if ((m_rightDrag == RightDrag::Pan || m_middlePan) && mouseMoved) {
        camera.Pan({delta.x, delta.y}, m_size.y);
    }
    if (hovered && io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) && mouseMoved) {
        camera.Orbit({delta.x, delta.y});
    }
    if (m_rightDrag != RightDrag::None || m_middlePan) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }

    // Wheel: dolly; Shift + wheel: movement speed (browsers often turn Shift + wheel into a horizontal one).
    if (hovered || m_rightDrag != RightDrag::None) {
        if (io.KeyShift) {
            const f32 notches = io.MouseWheel != 0.0f ? io.MouseWheel : io.MouseWheelH;
            if (notches != 0.0f) {
                camera.AdjustSpeed(-notches);
                char text[48];
                std::snprintf(text, sizeof(text), "Camera speed %.1f units/s", static_cast<double>(camera.Speed()));
                context.SetStatus(text);
            }
        } else if (io.MouseWheel != 0.0f) {
            camera.Dolly(io.MouseWheel);
        }
    }

    // Keyboard: while the viewport is hovered or focused, no text field is active and no modifier that
    // belongs to a shortcut (Ctrl+D, Ctrl+Z...) is held.
    const bool keyboard = (hovered || m_rightDrag != RightDrag::None || ImGui::IsWindowFocused()) &&
                          !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper;
    m_cameraMoving = false;
    if (keyboard) {
        auto axis = [](ImGuiKey positive, ImGuiKey negative) {
            return static_cast<f32>(ImGui::IsKeyDown(positive)) - static_cast<f32>(ImGui::IsKeyDown(negative));
        };
        const glm::vec3 move(axis(ImGuiKey_D, ImGuiKey_A), axis(ImGuiKey_E, ImGuiKey_Q), axis(ImGuiKey_W, ImGuiKey_S));
        if (move != glm::vec3(0.0f)) {
            camera.Move(move, context.Space() == GizmoSpace::World, io.DeltaTime);
            m_cameraMoving = true; // keys held: keep redrawing for a smooth movement
        }
        // Tools on 1-4 (QWER would collide with the movement keys), F frames the selection.
        if (ImGui::IsKeyPressed(ImGuiKey_1, false)) {
            context.SetTool(GizmoTool::Select);
        } else if (ImGui::IsKeyPressed(ImGuiKey_2, false)) {
            context.SetTool(GizmoTool::Move);
        } else if (ImGui::IsKeyPressed(ImGuiKey_3, false)) {
            context.SetTool(GizmoTool::Rotate);
        } else if (ImGui::IsKeyPressed(ImGuiKey_4, false)) {
            context.SetTool(GizmoTool::Scale);
        } else if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            context.FocusSelection();
        }
    }
}

bool ViewportPanel::IsViewedCamera(const EditorContext& context, Entity entity) {
    return context.GameViewActive() && context.GameCamera()->entity == entity;
}

Entity ViewportPanel::SceneIconAt(EditorContext& context, ImVec2 mouse) const {
    if (!context.ShowLightIcons()) {
        return kNullEntity;
    }
    const f32 radius = 9.0f * EditorTheme::Scale();
    Entity best;
    f32 bestDistance = radius * radius;
    World& world = context.GetWorld();
    auto consider = [&](Entity e) {
        if (HiddenNow(context, e)) {
            return;
        }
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
    };
    world.Select<const Light>().EachWithEntity([&](Entity e, const Light&) { consider(e); });
    world.Select<const Camera>().EachWithEntity([&](Entity e, const Camera&) {
        if (!IsViewedCamera(context, e)) {
            consider(e);
        }
    });
    return best;
}

void ViewportPanel::HandleSelection(EditorContext& context, bool hovered) {
    ImGuiIO& io = ImGui::GetIO();
    IViewportRenderer* renderer = context.Viewport();
    // Play and Pause: the scene runs as the game; nothing can be selected (Play clears the selection).
    const bool selectable = context.Mode() == EditorMode::Edit;
    // A finished GPU pick.
    if (renderer != nullptr && m_pickPending) {
        if (const std::optional<Entity> picked = renderer->TakePickResult()) {
            m_pickPending = false;
            if (!selectable) {
                return;
            }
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
    const bool gizmoBusy = m_gizmoHot; // queried inside the gizmo's ID scope (DrawGizmo runs first)
    if (selectable && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && !gizmoBusy) {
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
        if (GeometryEditor* geometry = context.Geometry()) {
            if (const std::optional<u32> handle = HandleAt(io.MousePos)) {
                const std::optional<GeometryTarget> target = geometry->TargetOf(context.GetWorld(), m_handleEntity);
                if (target) {
                    geometry->SelectPoint(m_handleEntity, *target, *handle, io.KeyShift);
                    return;
                }
            }
            if (!geometry->Points().indices.empty() && !io.KeyShift) {
                geometry->ClearPoints(); // a click beside the points leaves point editing, then picks as usual
                return;
            }
        }
        m_pickToggle = io.KeyCtrl || io.KeySuper;
        m_pickAdditive = io.KeyShift;
        if (const Entity icon = SceneIconAt(context, io.MousePos); !icon.IsNull()) {
            if (m_pickToggle) {
                context.GetSelection().Toggle(icon);
            } else if (m_pickAdditive) {
                context.GetSelection().Add(icon);
            } else {
                context.GetSelection().Set(icon);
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
    m_gizmoHot = false;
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
    // IsUsing/IsOver answer for the current ImGuizmo ID only: query them inside the same ID scope.
    ImGuizmo::PushID(static_cast<int>(entity.index));
    const bool changed = ImGuizmo::Manipulate(glm::value_ptr(m_view), glm::value_ptr(m_projection), operation, mode,
                                              glm::value_ptr(matrix), nullptr, snap ? snapValues : nullptr);
    const bool using_ = ImGuizmo::IsUsing();
    m_gizmoHot = using_ || ImGuizmo::IsOver();
    ImGuizmo::PopID();
    if (changed) {
        const LocalTransform local = LocalForWorld(world, ParentOf(world, entity), matrix);
        static const char* const kNames[] = {"Select", "Move", "Rotate", "Scale"};
        context.EditComponent(entity, local, true, kNames[static_cast<u32>(context.Tool())]);
    }
    if (m_gizmoWasUsing && !using_) {
        context.EndContinuousEdit(); // the drag ended: the next drag is a new undo step
    }
    m_gizmoWasUsing = using_;
}

std::optional<u32> ViewportPanel::HandleAt(ImVec2 mouse) const {
    const f32 radius = 8.0f * EditorTheme::Scale();
    f32 best = radius * radius;
    std::optional<u32> found;
    for (const Handle& handle : m_handles) {
        const f32 dx = handle.position.x - mouse.x;
        const f32 dy = handle.position.y - mouse.y;
        if (dx * dx + dy * dy <= best) {
            best = dx * dx + dy * dy;
            found = handle.index;
        }
    }
    return found;
}

void ViewportPanel::DrawControlPoints(EditorContext& context) {
    m_handles.clear();
    m_handleEntity = kNullEntity;
    GeometryEditor* geometry = context.Geometry();
    World& world = context.GetWorld();
    const Entity entity = context.GetSelection().Primary();
    if (geometry == nullptr) {
        return;
    }
    geometry->ValidatePoints(world, entity);
    const std::optional<GeometryTarget> target = geometry->TargetOf(world, entity);
    if (!target || context.GameViewActive()) {
        return;
    }
    const glm::mat4 matrix = WorldMatrix(world, entity);
    auto toScreen = [&](const glm::dvec3& local) { return Project(glm::vec3(matrix * glm::vec4(glm::vec3(local), 1.0f))); };

    // Control points (the polygon), and the editable points (handles): the same unless interpolated.
    std::vector<glm::dvec3> controls;
    std::vector<glm::dvec3> editable;
    glm::uvec2 grid{0, 0}; // surfaces: control net size
    bool closed = false;
    bool interpolated = false;
    if (target->kind == GeometryKind::Curve) {
        const CurveData& data = geometry->Library().Curve(target->id)->data;
        for (const glm::dvec4& p : data.points) {
            controls.emplace_back(p);
        }
        editable = EditablePoints(data);
        closed = data.closed;
        interpolated = data.interpolated.has_value();
    } else {
        const SurfaceData& data = geometry->Library().Surface(target->id)->data;
        for (const glm::dvec4& p : data.points) {
            controls.emplace_back(p);
        }
        editable = EditablePoints(data);
        grid = data.size;
        interpolated = data.interpolated.has_value();
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(m_origin, ImVec2(m_origin.x + m_size.x, m_origin.y + m_size.y), true);
    const f32 s = EditorTheme::Scale();
    const ImU32 polygon = Palette::Rgb(0x9aa6bd, interpolated ? 90 : 170); // text-muted
    auto line = [&](const glm::dvec3& a, const glm::dvec3& b) {
        const std::optional<ImVec2> p = toScreen(a);
        const std::optional<ImVec2> q = toScreen(b);
        if (p && q) {
            draw->AddLine(*p, *q, polygon, 1.0f * s);
        }
    };
    if (grid.x == 0) {
        for (usize i = 0; i + 1 < controls.size(); ++i) {
            line(controls[i], controls[i + 1]);
        }
        if (closed && controls.size() > 2) {
            line(controls.back(), controls.front());
        }
    } else {
        for (u32 v = 0; v < grid.y; ++v) {
            for (u32 u = 0; u < grid.x; ++u) {
                const usize i = static_cast<usize>(v) * grid.x + u;
                if (u + 1 < grid.x) {
                    line(controls[i], controls[i + 1]);
                }
                if (v + 1 < grid.y) {
                    line(controls[i], controls[i + grid.x]);
                }
            }
        }
    }
    if (interpolated) {
        for (const glm::dvec3& c : controls) {
            if (const std::optional<ImVec2> p = toScreen(c)) {
                draw->AddCircleFilled(*p, 2.0f * s, polygon); // derived control points, faint
            }
        }
    }
    const PointSelection& selection = geometry->Points();
    const bool ownSelection = selection.entity == entity && selection.target == *target;
    for (u32 i = 0; i < editable.size(); ++i) {
        const std::optional<ImVec2> p = toScreen(editable[i]);
        if (!p) {
            continue;
        }
        const bool selected =
            ownSelection && std::find(selection.indices.begin(), selection.indices.end(), i) != selection.indices.end();
        const f32 r = (selected ? 5.0f : 4.0f) * s;
        draw->AddCircleFilled(*p, r + 1.5f * s, Palette::Rgb(0x0b0d12, 220));
        draw->AddCircleFilled(*p, r, selected ? Palette::Beam : Palette::Rgb(0xe2e8f0, 255));
        m_handles.push_back({*p, i});
    }
    m_handleEntity = entity;
    draw->PopClipRect();
}

bool ViewportPanel::DrawPointGizmo(EditorContext& context) {
    GeometryEditor* geometry = context.Geometry();
    World& world = context.GetWorld();
    const Entity entity = context.GetSelection().Primary();
    if (geometry == nullptr || geometry->Points().indices.empty() || geometry->Points().entity != entity ||
        context.GameViewActive()) {
        if (m_pointGizmoWasUsing) {
            context.EndContinuousEdit();
            m_pointGizmoWasUsing = false;
        }
        return false;
    }
    const PointSelection selection = geometry->Points();
    const std::vector<glm::dvec3> points =
        selection.target.kind == GeometryKind::Curve ? EditablePoints(geometry->Library().Curve(selection.target.id)->data)
                                                     : EditablePoints(geometry->Library().Surface(selection.target.id)->data);
    glm::dvec3 centroid(0.0);
    for (const u32 i : selection.indices) {
        centroid += points[i];
    }
    centroid /= static_cast<f64>(selection.indices.size());
    const glm::mat4 world_ = WorldMatrix(world, entity);
    glm::mat4 matrix(1.0f);
    matrix[3] = world_ * glm::vec4(glm::vec3(centroid), 1.0f);
    if (context.Space() == GizmoSpace::Local) {
        for (int axis = 0; axis < 3; ++axis) {
            matrix[axis] = glm::vec4(glm::normalize(glm::vec3(world_[axis])), 0.0f);
        }
    }
    ImGuizmo::SetOrthographic(false);
    ImGuizmo::SetDrawlist(ImGui::GetWindowDrawList());
    ImGuizmo::SetRect(m_origin.x, m_origin.y, m_size.x, m_size.y);
    const bool snap = ImGui::GetIO().KeyCtrl;
    const f32 snapValues[3] = {0.25f, 0.25f, 0.25f};
    ImGuizmo::PushID(-1 - static_cast<int>(entity.index)); // apart from the entity gizmo's id
    const glm::vec3 before(matrix[3]);
    const bool changed = ImGuizmo::Manipulate(glm::value_ptr(m_view), glm::value_ptr(m_projection), ImGuizmo::TRANSLATE,
                                              context.Space() == GizmoSpace::Local ? ImGuizmo::LOCAL : ImGuizmo::WORLD,
                                              glm::value_ptr(matrix), nullptr, snap ? snapValues : nullptr);
    const bool using_ = ImGuizmo::IsUsing();
    m_gizmoHot = using_ || ImGuizmo::IsOver();
    ImGuizmo::PopID();
    if (changed) {
        // The world-space move in the asset's local space (the entity may be rotated and scaled).
        const glm::vec3 worldDelta = glm::vec3(matrix[3]) - before;
        const glm::dvec3 localDelta = glm::dvec3(glm::inverse(glm::mat3(world_)) * worldDelta);
        std::string error;
        std::unique_ptr<IUndoableCommand> command;
        if (selection.target.kind == GeometryKind::Curve) {
            CurveData data = geometry->Library().Curve(selection.target.id)->data;
            if (MovePoints(data, selection.indices, localDelta, error)) {
                command = geometry->MakeCurveEdit(selection.target.id, std::move(data), "Move points", true);
            }
        } else {
            SurfaceData data = geometry->Library().Surface(selection.target.id)->data;
            if (MovePoints(data, selection.indices, localDelta, error)) {
                command = geometry->MakeSurfaceEdit(selection.target.id, std::move(data), "Move points", true);
            }
        }
        if (command) {
            context.Execute(std::move(command));
        } else if (!error.empty()) {
            context.SetStatus("Cannot move: " + error);
        }
    }
    if (m_pointGizmoWasUsing && !using_) {
        context.EndContinuousEdit();
    }
    m_pointGizmoWasUsing = using_;
    return true;
}

void ViewportPanel::DrawColliders(EditorContext& context) {
    World& world = context.GetWorld();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(m_origin, ImVec2(m_origin.x + m_size.x, m_origin.y + m_size.y), true);
    const f32 s = EditorTheme::Scale();
    world.Select<const Collider>().EachWithEntity([&](Entity e, const Collider& collider) {
        if (HiddenNow(context, e)) {
            return;
        }
        const glm::mat4 matrix = WorldMatrix(world, e);
        // The shape in world space as the physics scene builds it: the node's rotation and position, the
        // absolute world scale applied to the shape's dimensions.
        const glm::vec3 axisX(matrix[0]);
        const glm::vec3 axisY(matrix[1]);
        const glm::vec3 axisZ(matrix[2]);
        const glm::vec3 scale(glm::length(axisX), glm::length(axisY), glm::length(axisZ));
        if (scale.x <= 0.0f || scale.y <= 0.0f || scale.z <= 0.0f) {
            return;
        }
        const glm::vec3 ux = axisX / scale.x;
        const glm::vec3 uy = axisY / scale.y;
        const glm::vec3 uz = axisZ / scale.z;
        const glm::vec3 centre = glm::vec3(matrix * glm::vec4(collider.offset, 1.0f));
        const bool selected = context.GetSelection().Contains(e);
        const ImU32 color = selected ? Palette::Rgb(0x34d399, 255) : Palette::Rgb(0x34d399, collider.trigger ? 70 : 110);
        const f32 width = (selected ? 1.5f : 1.0f) * s;
        auto line = [&](const glm::vec3& a, const glm::vec3& b) {
            const std::optional<ImVec2> pa = Project(a);
            const std::optional<ImVec2> pb = Project(b);
            if (pa && pb) {
                draw->AddLine(*pa, *pb, color, width);
            }
        };
        auto circle = [&](const glm::vec3& c, const glm::vec3& u, const glm::vec3& v, f32 r) {
            constexpr int kSegments = 32;
            glm::vec3 previous = c + u * r;
            for (int i = 1; i <= kSegments; ++i) {
                const f32 a = 6.2831853f * static_cast<f32>(i) / kSegments;
                const glm::vec3 next = c + (u * std::cos(a) + v * std::sin(a)) * r;
                line(previous, next);
                previous = next;
            }
        };
        switch (static_cast<ColliderShape>(collider.shape)) {
        case ColliderShape::Box: {
            const glm::vec3 half = 0.5f * collider.size * scale;
            glm::vec3 corners[8];
            for (int i = 0; i < 8; ++i) {
                corners[i] = centre + ux * ((i & 1) ? half.x : -half.x) + uy * ((i & 2) ? half.y : -half.y) +
                             uz * ((i & 4) ? half.z : -half.z);
            }
            for (int i = 0; i < 8; ++i) {
                for (const int bit : {1, 2, 4}) {
                    if ((i & bit) == 0) {
                        line(corners[i], corners[i | bit]);
                    }
                }
            }
            break;
        }
        case ColliderShape::Sphere: {
            const f32 r = collider.radius * std::max({scale.x, scale.y, scale.z});
            circle(centre, ux, uy, r);
            circle(centre, uy, uz, r);
            circle(centre, uz, ux, r);
            break;
        }
        case ColliderShape::Capsule: {
            const f32 r = collider.radius * std::max(scale.x, scale.z);
            const f32 h = 0.5f * collider.height * scale.y;
            const glm::vec3 top = centre + uy * h;
            const glm::vec3 bottom = centre - uy * h;
            circle(top, ux, uz, r);
            circle(bottom, ux, uz, r);
            for (const glm::vec3& side : {ux, -ux, uz, -uz}) {
                line(top + side * r, bottom + side * r);
            }
            // The caps: half circles over the ends.
            for (const glm::vec3& across : {ux, uz}) {
                constexpr int kSegments = 16;
                for (int end = 0; end < 2; ++end) {
                    const glm::vec3 c = end == 0 ? top : bottom;
                    const glm::vec3 out = end == 0 ? uy : -uy;
                    glm::vec3 previous = c + across * r;
                    for (int i = 1; i <= kSegments; ++i) {
                        const f32 a = 3.14159265f * static_cast<f32>(i) / kSegments;
                        const glm::vec3 next = c + (across * std::cos(a) + out * std::sin(a)) * r;
                        line(previous, next);
                        previous = next;
                    }
                }
            }
            break;
        }
        }
    });
    draw->PopClipRect();
}

void ViewportPanel::DrawSceneIcons(EditorContext& context) {
    World& world = context.GetWorld();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(m_origin, ImVec2(m_origin.x + m_size.x, m_origin.y + m_size.y), true);
    const f32 s = EditorTheme::Scale();
    world.Select<const Light>().EachWithEntity([&](Entity e, const Light& light) {
        if (HiddenNow(context, e)) {
            return;
        }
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
        if (light.type == static_cast<u32>(LightType::Directional) || light.type == static_cast<u32>(LightType::Spot)) {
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
    // Cameras: a small view frustum along the node's -Z axis (not the one the viewport looks through).
    world.Select<const Camera>().EachWithEntity([&](Entity e, const Camera& camera) {
        if (IsViewedCamera(context, e) || HiddenNow(context, e)) {
            return;
        }
        const glm::mat4 matrix = WorldMatrix(world, e);
        const glm::vec3 origin(matrix[3]);
        const std::optional<ImVec2> p = Project(origin);
        if (!p) {
            return;
        }
        const glm::vec3 forward = -glm::normalize(glm::vec3(matrix[2]));
        const glm::vec3 up = glm::normalize(glm::vec3(matrix[1]));
        const glm::vec3 right = glm::normalize(glm::cross(forward, up));
        const f32 depth = 1.2f;
        const f32 halfHeight = depth * std::tan(glm::radians(std::clamp(camera.fovDegrees, 5.0f, 150.0f)) * 0.5f);
        const f32 halfWidth = halfHeight * 16.0f / 9.0f;
        const bool selected = context.GetSelection().Contains(e);
        const ImU32 color = selected ? Palette::Beam : (camera.active ? Palette::Rgb(0xf1f5f9, 230) : Palette::TextMuted);
        std::optional<ImVec2> corners[4];
        const f32 sx[4] = {-1, 1, 1, -1};
        const f32 sy[4] = {-1, -1, 1, 1};
        for (int i = 0; i < 4; ++i) {
            corners[i] = Project(origin + forward * depth + right * (sx[i] * halfWidth) + up * (sy[i] * halfHeight));
        }
        for (int i = 0; i < 4; ++i) {
            if (corners[i]) {
                draw->AddLine(*p, *corners[i], color, 1.0f * s);
                if (corners[(i + 1) % 4]) {
                    draw->AddLine(*corners[i], *corners[(i + 1) % 4], color, 1.0f * s);
                }
            }
        }
        const f32 r = 5.0f * s;
        draw->AddRectFilled(ImVec2(p->x - r - 2.0f * s, p->y - r - 2.0f * s), ImVec2(p->x + r + 2.0f * s, p->y + r + 2.0f * s),
                            selected ? Palette::Beam : Palette::Rgb(0x0b0d12, 200), 2.0f * s);
        draw->AddRectFilled(ImVec2(p->x - r, p->y - r), ImVec2(p->x + r, p->y + r), color, 1.5f * s);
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
            const char* icon;
            const char* tooltip;
            GizmoTool tool;
        };
        static const ToolEntry kTools[] = {{ICON_VT_SELECT "##select", "Select (1)", GizmoTool::Select},
                                           {ICON_VT_MOVE "##move", "Move (2)", GizmoTool::Move},
                                           {ICON_VT_ROTATE "##rotate", "Rotate (3)", GizmoTool::Rotate},
                                           {ICON_VT_SCALE "##scale", "Scale (4)", GizmoTool::Scale}};
        for (const ToolEntry& entry : kTools) {
            if (EditorTheme::IconButton(entry.icon, entry.tooltip, context.Tool() == entry.tool)) {
                context.SetTool(entry.tool);
            }
            ImGui::SameLine();
        }
        const bool local = context.Space() == GizmoSpace::Local;
        if (EditorTheme::IconButton(local ? ICON_VT_AXES "##space" : ICON_VT_WORLD "##space",
                                    local ? "Gizmo space: local (click for world; Ctrl while dragging snaps)"
                                          : "Gizmo space: world (click for local; Ctrl while dragging snaps)")) {
            context.SetSpace(local ? GizmoSpace::World : GizmoSpace::Local);
        }

    }
    EndPill();

    // Top right: view options.
    if (BeginPill("##hud_view", ImVec2(m_origin.x + m_size.x - margin, m_origin.y + margin), ImVec2(1, 0))) {
        ImGui::SetNextItemWidth(130.0f * s);
        if (ImGui::BeginCombo("##debug", ViewModeLabel(context.DebugMode()))) {
            for (const ViewModeEntry& entry : ViewModes()) {
                if (entry.group) {
                    ImGui::Separator();
                }
                if (ImGui::Selectable(entry.label, entry.mode == context.DebugMode())) {
                    context.SetDebugMode(entry.mode);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        bool grid = context.ShowGrid();
        if (EditorTheme::IconButton(ICON_VT_GRID "##grid", "Grid", grid)) {
            context.SetShowGrid(!grid);
        }
        ImGui::SameLine();
        bool icons = context.ShowLightIcons();
        if (EditorTheme::IconButton(ICON_VT_LIGHT "##icons", "Icons of lights and cameras", icons)) {
            context.SetShowLightIcons(!icons);
        }
        ImGui::SameLine();
        bool game = context.GameView();
        if (EditorTheme::IconButton(ICON_VT_CAMERA "##game", context.GameCamera() || context.Mode() == EditorMode::Edit
                                        ? "Game camera: in Play mode, look through the scene's active camera (what the exported game shows)."
                                        : "Game camera: the scene has no active camera, Play mode uses the editor camera.",
                                    game)) {
            context.SetGameView(!game);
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
        if (context.GameViewActive()) {
            ImGui::Text("Game camera · %.*s · %.0f fps", static_cast<int>(backend.size()), backend.data(),
                        static_cast<double>(ImGui::GetIO().Framerate));
        } else if (context.Mode() == EditorMode::Play) {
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
