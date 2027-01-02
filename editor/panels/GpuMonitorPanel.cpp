#include "panels/GpuMonitorPanel.h"

#include <algorithm>

#include <imgui.h>

#include "core/EditorTheme.h"
#include "render/GpuLoadGovernor.h"

namespace vt::editor {

void GpuMonitorPanel::OnGui(EditorContext& context) {
    GpuLoadGovernor* load = context.GpuLoad();
    if (load == nullptr) {
        ImGui::TextDisabled("No GPU in this build.");
        return;
    }
    ImGui::Text("Last submission: %.1f ms   slowest: %.1f ms", load->LastSeconds() * 1000.0, load->MaxSeconds() * 1000.0);
    ImGui::Text("Unfinished submissions: %llu   frames that waited: %llu   slow submissions: %llu",
                static_cast<unsigned long long>(load->InFlight()), static_cast<unsigned long long>(load->WaitedFrames()),
                static_cast<unsigned long long>(load->SlowCount()));
    const auto& history = load->History();
    const f32 peak = std::max(*std::max_element(history.begin(), history.end()), 33.0f);
    ImGui::PlotLines("##history", history.data(), static_cast<int>(history.size()), static_cast<int>(load->HistoryStart()),
                     "GPU time per submission (ms)", 0.0f, peak * 1.1f, ImVec2(-1.0f, 60.0f));
    ImGui::Separator();

    bool protection = load->Enabled();
    if (ImGui::Checkbox("GPU load protection", &protection)) {
        load->SetEnabled(protection);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("A submission slower than %.0f ms turns the heaviest parts off one step at a time, before the\n"
                          "operating system resets the GPU (about 2 s). They come back after a calm period.",
                          load->Settings().slowSeconds * 1000.0);
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, load->Level() == GpuLoadLevel::Full ? Palette::TextDim : Palette::Warn);
    ImGui::Text("level: %s", GpuLoadLevelName(load->Level()));
    ImGui::PopStyleColor();

    bool adaptive = load->AdaptiveParticles();
    if (ImGui::Checkbox("Adaptive particle budget (diagnostic)", &adaptive)) {
        load->SetAdaptiveParticles(adaptive);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draws fewer particles while submissions take longer than 33 ms, more when they are faster.");
    }
    ImGui::SameLine();
    ImGui::TextDisabled("particles drawn: %.0f%%", static_cast<double>(load->ParticleFraction()) * 100.0);
}

} // namespace vt::editor
