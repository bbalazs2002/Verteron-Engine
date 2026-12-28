#include "panels/SettingsPanel.h"

#include <cmath>

#include <imgui.h>

#include "core/EditorTheme.h"
#include "platform/PlatformServices.h"

namespace vt::editor {

namespace {

int Percent(f32 factor) {
    return static_cast<int>(std::lround(factor * 100.0f));
}

} // namespace

void SettingsPanel::OnGui(EditorContext& context) {
    InterfaceScale& scale = context.UiScale();
    EditorTheme::SectionTitle("INTERFACE");

    bool automatic = scale.Automatic();
    if (ImGui::Checkbox("Size from the screen", &automatic)) {
        if (automatic) {
            scale.SetAutomatic();
        } else {
            scale.SetManual(scale.Value());
        }
    }
    const platform::ScreenSize screen = platform::Screen();
    ImGui::TextDisabled("Screen %u x %u, pixel ratio %.2f: automatic size %d %%", screen.width, screen.height,
                        static_cast<double>(platform::DevicePixelRatio()), Percent(scale.AutomaticValue()));

    // The new size is applied when the slider is released: resizing the slider under the mouse while it is
    // dragged would make it jump.
    if (!ImGui::IsAnyItemActive() || m_dragPercent == 0) {
        m_dragPercent = Percent(scale.Value());
    }
    ImGui::BeginDisabled(automatic);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderInt("##size", &m_dragPercent, Percent(InterfaceScale::kMin), Percent(InterfaceScale::kMax), "Interface size %d %%",
                     ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        scale.SetManual(static_cast<f32>(m_dragPercent) / 100.0f);
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("Ctrl+= larger, Ctrl+- smaller, Ctrl+0 automatic");
}

} // namespace vt::editor
