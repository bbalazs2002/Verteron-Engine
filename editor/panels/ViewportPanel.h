#pragma once

// The scene view: the image of the viewport renderer, the editor camera controls, click selection (GPU
// picking; light icons are picked on the CPU), the transform gizmo (ImGuizmo) and HUD pills (tools, view
// options, statistics) in the corners (VisualDesign 2).

#include <optional>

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
    bool m_cameraMoving = false;
    bool m_gizmoHot = false; // the gizmo is hovered or dragged (no click selection then)
    bool m_gizmoWasUsing = false;
    bool m_pickPending = false;
    bool m_pickAdditive = false;
    bool m_pickToggle = false;
    ImVec2 m_pressPosition{0, 0};
    bool m_pressed = false;
};

} // namespace vt::editor
