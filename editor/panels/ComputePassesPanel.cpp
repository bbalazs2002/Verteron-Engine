#include "panels/ComputePassesPanel.h"

#include <imgui.h>

#include "core/EditorTheme.h"

namespace vt::editor {

void ComputePassesPanel::OnGui(EditorContext& context) {
    IViewportRenderer* renderer = context.Viewport();
    if (renderer == nullptr) {
        ImGui::TextDisabled("No GPU renderer");
        return;
    }
    const std::vector<RenderPassInfo> passes = renderer->Passes();
    int index = 0;
    for (const RenderPassInfo& pass : passes) {
        ImGui::PushID(index++);
        ImGui::BeginDisabled(!pass.active);
        ImGui::Selectable(pass.name, false, ImGuiSelectableFlags_AllowOverlap);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s%s", pass.detail, pass.active ? "" : " (inactive)");
        }
        EditorTheme::TypeTag(pass.compute ? "COMPUTE" : "RENDER", pass.compute);
        ImGui::EndDisabled();
        ImGui::PopID();
    }
}

} // namespace vt::editor
