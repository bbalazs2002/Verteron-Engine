#pragma once

// The engine log (LogBuffer): level filter, text filter, auto-scroll, clear.

#include <memory>
#include <string>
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
    std::shared_ptr<LogBuffer> m_buffer;
    std::vector<LogBuffer::Line> m_lines;
    u64 m_seen = 0;
    std::string m_filter;
    bool m_showInfo = true;
    bool m_showWarnings = true;
    bool m_showErrors = true;
    bool m_autoScroll = true;
};

} // namespace vt::editor
