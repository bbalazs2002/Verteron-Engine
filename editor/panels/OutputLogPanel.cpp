#include "panels/OutputLogPanel.h"

#include <algorithm>
#include <cstdio>

#include <imgui.h>

#include "core/EditorContext.h"
#include "core/EditorTheme.h"

namespace vt::editor {

RedrawPolicy OutputLogPanel::Redraw() const {
    return m_buffer->LastSequence() != m_seen ? RedrawPolicy::Continuous : RedrawPolicy::OnInput;
}

bool OutputLogPanel::Shown(const LogBuffer::Line& line) const {
    switch (line.level) {
    case LogLevel::Trace:
    case LogLevel::Debug:
    case LogLevel::Info:
        if (!m_showInfo) {
            return false;
        }
        break;
    case LogLevel::Warning:
        if (!m_showWarnings) {
            return false;
        }
        break;
    case LogLevel::Error:
    case LogLevel::Fatal:
        if (!m_showErrors) {
            return false;
        }
        break;
    }
    return m_filter.empty() || line.text.find(m_filter) != std::string::npos;
}

// Copy all: every line of the log, whatever the filters show. Copy: the selected lines that are shown.
void OutputLogPanel::Copy(bool selectedOnly, EditorContext& context) const {
    std::vector<LogBuffer::Line> lines;
    for (const LogBuffer::Line& line : m_lines) {
        if (!selectedOnly || (m_selected.contains(line.sequence) && Shown(line))) {
            lines.push_back(line);
        }
    }
    if (lines.empty()) {
        return;
    }
    ImGui::SetClipboardText(LogLinesText(lines).c_str());
    char status[64];
    std::snprintf(status, sizeof(status), "Copied %zu log line%s", lines.size(), lines.size() == 1 ? "" : "s");
    context.SetStatus(status);
}

void OutputLogPanel::OnGui(EditorContext& context) {
    const u64 last = m_buffer->LastSequence();
    const bool fresh = last != m_seen;
    if (fresh) {
        m_buffer->Snapshot(m_lines);
        m_seen = last;
        m_heightsWidth = -1.0f; // new lines: measure again
        if (!m_lines.empty()) {
            const u64 oldest = m_lines.front().sequence;
            std::erase_if(m_selected, [oldest](u64 sequence) { return sequence < oldest; });
        }
    }
    // Toolbar.
    if (EditorTheme::ToolButton("Clear", false)) {
        m_buffer->Clear();
        m_lines.clear();
        m_selected.clear();
    }
    ImGui::SameLine();
    if (EditorTheme::ToolButton("Copy all", false)) {
        Copy(false, context);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Copy the whole log to the clipboard");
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
    // Auto-scroll follows new lines only while the view is at the end (as of the last frame): scrolling up with
    // the wheel stops it, scrolling back to the end resumes it (a steady stream of lines no longer pins the view).
    // The scroll limit is a frame behind the content, so "at the end" allows a couple of lines.
    const bool atEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.0f * ImGui::GetTextLineHeightWithSpacing();
    ImGui::PushFont(EditorTheme::Fonts().mono, FontSize::Mono);
    ImFont* font = ImGui::GetFont();
    const f32 fontSize = ImGui::GetFontSize();
    // Long lines wrap at the panel's width (no horizontal scrolling needed).
    const f32 wrap = std::max(ImGui::GetContentRegionAvail().x, 40.0f);
    if (wrap != m_heightsWidth || m_heights.size() != m_lines.size()) {
        m_heights.resize(m_lines.size());
        for (usize i = 0; i < m_lines.size(); ++i) {
            m_heights[i] = font->CalcTextSizeA(fontSize, FLT_MAX, wrap, m_lines[i].text.c_str()).y;
        }
        m_heightsWidth = wrap;
    }
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Header, Palette::BeamSoft);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Palette::Rgb(0xf59e0b, 20));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, Palette::BeamSoft);
    std::vector<u64> shown; // in order, for Shift+click ranges and Ctrl+A
    shown.reserve(m_lines.size());
    u64 clicked = 0;
    bool selectAll = false;
    for (usize i = 0; i < m_lines.size(); ++i) {
        const LogBuffer::Line& line = m_lines[i];
        if (!Shown(line)) {
            continue;
        }
        shown.push_back(line.sequence);
        ImU32 color = Palette::TextMuted;
        if (line.level == LogLevel::Warning) {
            color = Palette::Warn;
        } else if (line.level == LogLevel::Error || line.level == LogLevel::Fatal) {
            color = Palette::Err;
        }
        ImGui::PushID(static_cast<int>(line.sequence & 0x7fffffff));
        if (ImGui::Selectable("##line", m_selected.contains(line.sequence), ImGuiSelectableFlags_None,
                              ImVec2(wrap, m_heights[i]))) {
            clicked = line.sequence;
        }
        if (ImGui::BeginPopupContextItem("##menu")) {
            if (!m_selected.contains(line.sequence)) {
                m_selected = {line.sequence};
                m_anchor = line.sequence;
            }
            if (ImGui::MenuItem("Copy", "Ctrl+C")) {
                Copy(true, context);
            }
            if (ImGui::MenuItem("Copy all")) {
                Copy(false, context);
            }
            if (ImGui::MenuItem("Select all", "Ctrl+A")) {
                selectAll = true;
            }
            ImGui::EndPopup();
        }
        if (ImGui::IsItemVisible()) {
            ImGui::GetWindowDrawList()->AddText(font, fontSize, ImGui::GetItemRectMin(), color, line.text.c_str(),
                                                nullptr, wrap);
        }
        ImGui::PopID();
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();
    // The click, once every shown line is known: Shift+click selects the range from the anchor (Ctrl+Shift adds
    // it), Ctrl+click toggles one line, a plain click selects one line.
    if (clicked != 0) {
        const auto at = std::find(shown.begin(), shown.end(), clicked);
        const auto anchor = std::find(shown.begin(), shown.end(), m_anchor);
        if (io.KeyShift && anchor != shown.end()) {
            if (!io.KeyCtrl) {
                m_selected.clear();
            }
            m_selected.insert(std::min(at, anchor), std::max(at, anchor) + 1);
        } else if (io.KeyCtrl) {
            if (!m_selected.erase(clicked)) {
                m_selected.insert(clicked);
            }
            m_anchor = clicked;
        } else {
            m_selected = {clicked};
            m_anchor = clicked;
        }
    }
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (focused && !io.WantTextInput) {
        selectAll = selectAll || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A);
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C)) {
            Copy(true, context);
        }
    }
    if (selectAll) {
        m_selected.insert(shown.begin(), shown.end());
    }
    if (fresh && m_autoScroll && atEnd) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

} // namespace vt::editor
