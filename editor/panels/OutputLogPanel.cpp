#include "panels/OutputLogPanel.h"

#include <imgui.h>

#include "core/EditorTheme.h"

namespace vt::editor {

RedrawPolicy OutputLogPanel::Redraw() const {
    return m_buffer->LastSequence() != m_seen ? RedrawPolicy::Continuous : RedrawPolicy::OnInput;
}

void OutputLogPanel::OnGui(EditorContext&) {
    const u64 last = m_buffer->LastSequence();
    const bool fresh = last != m_seen;
    if (fresh) {
        m_buffer->Snapshot(m_lines);
        m_seen = last;
    }
    // Toolbar.
    if (EditorTheme::ToolButton("Clear", false)) {
        m_buffer->Clear();
        m_lines.clear();
    }
    ImGui::SameLine();
    char label[32];
    std::snprintf(label, sizeof(label), "Info %zu", m_buffer->Count(LogLevel::Info));
    if (EditorTheme::ToolButton(label, m_showInfo)) {
        m_showInfo = !m_showInfo;
    }
    ImGui::SameLine();
    std::snprintf(label, sizeof(label), "Warnings %zu", m_buffer->Count(LogLevel::Warning));
    if (EditorTheme::ToolButton(label, m_showWarnings)) {
        m_showWarnings = !m_showWarnings;
    }
    ImGui::SameLine();
    std::snprintf(label, sizeof(label), "Errors %zu", m_buffer->Count(LogLevel::Error) + m_buffer->Count(LogLevel::Fatal));
    if (EditorTheme::ToolButton(label, m_showErrors)) {
        m_showErrors = !m_showErrors;
    }
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &m_autoScroll);
    ImGui::SameLine();
    char filter[64];
    std::snprintf(filter, sizeof(filter), "%s", m_filter.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputTextWithHint("##filter", "Filter", filter, sizeof(filter))) {
        m_filter = filter;
    }

    ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Bg);
    ImGui::BeginChild("lines", ImVec2(0, 0), ImGuiChildFlags_Borders);
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
    for (const LogBuffer::Line& line : m_lines) {
        ImU32 color = Palette::TextMuted;
        switch (line.level) {
        case LogLevel::Trace:
        case LogLevel::Debug:
        case LogLevel::Info:
            if (!m_showInfo) {
                continue;
            }
            break;
        case LogLevel::Warning:
            if (!m_showWarnings) {
                continue;
            }
            color = Palette::Warn;
            break;
        case LogLevel::Error:
        case LogLevel::Fatal:
            if (!m_showErrors) {
                continue;
            }
            color = Palette::Err;
            break;
        }
        if (!m_filter.empty() && line.text.find(m_filter) == std::string::npos) {
            continue;
        }
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(line.text.c_str());
        ImGui::PopStyleColor();
    }
    if (fresh && m_autoScroll) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

} // namespace vt::editor
