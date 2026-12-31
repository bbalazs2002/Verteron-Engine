#pragma once

// The scene view: the image of the viewport renderer, the editor camera controls, click selection (GPU
// picking; light icons are picked on the CPU), the transform gizmo (ImGuizmo) and HUD pills (tools, view
// options, statistics) in the corners (VisualDesign 2). The selected curve's or surface's control points
// are drawn over the image; a click selects a point (Shift adds) and the Move gizmo then moves the points.

#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <imgui.h>

#include "core/IEditorPanel.h"

namespace vt::editor {

class ViewportPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"viewport", "Viewport", DockSlot::Center, true}; }
    void OnGui(EditorContext& context) override;
    void OnEvent(EditorContext& context, const EditorEvent& event) override;
    bool NoPadding() const override { return true; }
    int WindowFlags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }
    RedrawPolicy Redraw() const override { return m_cameraMoving ? RedrawPolicy::Continuous : RedrawPolicy::OnInput; }

    // True while the camera moves from held keys: the editor keeps redrawing.
    bool CameraMoving() const { return m_cameraMoving; }

private:
    void HandleCamera(EditorContext& context, bool hovered);
    void HandleSelection(EditorContext& context, bool hovered);
    void DrawGizmo(EditorContext& context);
    void DrawSceneIcons(EditorContext& context);
    // Collider outlines (Collider components): faint for all, bright for the selection.
    void DrawColliders(EditorContext& context);
    // Control polygon and point handles of the primary selection's curve or surface (fills m_handles).
    void DrawControlPoints(EditorContext& context);
    // Moves the selected control points with the gizmo; returns true if it handled the gizmo this frame.
    bool DrawPointGizmo(EditorContext& context);
    // The handle under the mouse (index into the editable points), if any.
    std::optional<u32> HandleAt(ImVec2 mouse) const;
    void DrawHud(EditorContext& context);
    // Screen position of a world point (nullopt behind the camera).
    std::optional<ImVec2> Project(glm::vec3 world) const;
    // The camera the viewport currently looks through (no icon for it).
    static bool IsViewedCamera(const EditorContext& context, Entity entity);
    Entity SceneIconAt(EditorContext& context, ImVec2 mouse) const;

    ImVec2 m_origin{0, 0}; // image rect in screen pixels
    ImVec2 m_size{1, 1};
    glm::mat4 m_view{1.0f};
    glm::mat4 m_projection{1.0f};
    enum class RightDrag : u8 { None, Look, Pan };
    RightDrag m_rightDrag = RightDrag::None;
    bool m_middlePan = false;
    bool m_focusClick = false; // the click that gave the game its input: held, not passed to the game
    bool m_cameraMoving = false;
    bool m_gizmoHot = false; // the gizmo is hovered or dragged (no click selection then)
    bool m_gizmoWasUsing = false;
    bool m_pickPending = false;
    bool m_pickAdditive = false;
    bool m_pickToggle = false;
    struct Handle {
        ImVec2 position;
        u32 index;
    };
    std::vector<Handle> m_handles; // this frame's control point handles (screen space)
    Entity m_handleEntity;
    bool m_pointGizmoWasUsing = false;
    ImVec2 m_pressPosition{0, 0};
    bool m_pressed = false;
};

} // namespace vt::editor
