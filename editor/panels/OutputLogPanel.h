#pragma once

// The engine log (LogBuffer): level filter, text filter, auto-scroll, clear; wrapped lines that can be selected
// (click, Shift+click, Ctrl+click, Ctrl+A) and copied (Ctrl+C, the context menu), and Copy all.

#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "core/IEditorPanel.h"
#include "core/LogCapture.h"

namespace vt::editor {

class OutputLogPanel final : public IEditorPanel {
public:
    explicit OutputLogPanel(std::shared_ptr<LogBuffer> buffer) : m_buffer(std::move(buffer)) {}
    PanelInfo Info() const override { return {"output", "Output Log", DockSlot::Bottom, true}; }
    void OnGui(EditorContext& context) override;
    // New lines must appear without input.
    RedrawPolicy Redraw() const override;

private:
    bool Shown(const LogBuffer::Line& line) const;
    void Copy(bool selectedOnly, EditorContext& context) const;

    std::shared_ptr<LogBuffer> m_buffer;
    std::vector<LogBuffer::Line> m_lines;
    std::vector<f32> m_heights; // wrapped height of each line at m_heightsWidth
    f32 m_heightsWidth = -1.0f;
    u64 m_seen = 0;
    std::string m_filter;
    bool m_showInfo = true;
    bool m_showWarnings = true;
    bool m_showErrors = true;
    bool m_autoScroll = true;
    std::unordered_set<u64> m_selected; // line sequence numbers (stable while older lines drop out)
    u64 m_anchor = 0;                   // Shift+click selects from here
};

} // namespace vt::editor
