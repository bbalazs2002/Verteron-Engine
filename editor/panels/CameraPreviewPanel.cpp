#include "panels/CameraPreviewPanel.h"

#include <algorithm>
#include <optional>

#include <imgui.h>

#include "core/EditorTheme.h"
#include "scene/CameraView.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

void CameraPreviewPanel::OnGui(EditorContext& context) {
    // While the game runs (Play or Pause) the game view already shows the active camera: no second scene render.
    if (context.Mode() != EditorMode::Edit) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
        ImGui::TextWrapped("The preview is off while the game runs: the game view shows the active camera.");
        ImGui::PopStyleColor();
        return;
    }
    World& world = context.GetWorld();
    const Entity selected = context.GetSelection().Primary();
    Entity camera = kNullEntity;
    bool fromSelection = false;
    if (world.IsAlive(selected) && world.Has<Camera>(selected) && world.Has<LocalTransform>(selected)) {
        camera = selected;
        fromSelection = true;
    } else if (const std::optional<ActiveCamera> active = FindActiveCameraPose(world)) {
        camera = active->entity;
    }
    if (camera.IsNull()) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
        ImGui::TextWrapped("Select a camera to see its image. The scene has no active camera (Create > Camera).");
        ImGui::PopStyleColor();
        return;
    }

    const Camera& settings = *world.GetConst<Camera>(camera);
    ImGui::TextUnformatted(DisplayName(world, camera).c_str());
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextDim);
    ImGui::Text("· %.0f° FOV%s%s", static_cast<double>(settings.fovDegrees),
                fromSelection ? "" : " · the scene's active camera", settings.active ? "" : " · inactive");
    ImGui::PopStyleColor();

    ICameraPreview* preview = context.CameraPreview();
    if (preview == nullptr) {
        ImGui::TextDisabled("No GPU preview in this build.");
        return;
    }
    preview->Request(camera);
    const ImVec2 available = ImGui::GetContentRegionAvail();
    if (!preview->HasImage(camera) || available.x < 8.0f || available.y < 8.0f) {
        ImGui::TextDisabled("Rendering...");
        return;
    }
    // Fit the image (the viewport's aspect ratio) into the panel, centred.
    const f32 aspect = static_cast<f32>(preview->Width()) / static_cast<f32>(std::max(preview->Height(), 1u));
    ImVec2 size(available.x, available.x / aspect);
    if (size.y > available.y) {
        size = ImVec2(available.y * aspect, available.y);
    }
    const ImVec2 cursor = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(cursor.x + (available.x - size.x) * 0.5f, cursor.y + (available.y - size.y) * 0.5f));
    ImGui::Image(ImTextureRef(preview->Texture()), size);
}

} // namespace vt::editor
