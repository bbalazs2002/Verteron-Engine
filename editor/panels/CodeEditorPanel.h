#pragma once

// The code editor's place in the panel layout. Inside a server project text files open in the Monaco
// overlay of the page (Content Browser > Files, double click), and this panel says so. In the demo (no
// project) it shows the sample project's files read-only, with simple syntax colouring, so the feature is
// visible; saving and building are shown disabled. Files that are not text (the game module, images,
// models) show a description of what they are, in both cases.

#include <string>
#include <vector>

#include "core/IEditorPanel.h"

namespace vt::editor {

class CodeEditorPanel final : public IEditorPanel {
public:
    static constexpr const char* kId = "code";
    PanelInfo Info() const override { return {kId, "Code Editor", DockSlot::Center, false}; }
    void OnGui(EditorContext& context) override;
    void OnEvent(EditorContext& context, const EditorEvent& event) override;

    const std::vector<std::string>& OpenFiles() const { return m_open; }
    const std::string& ActiveFile() const { return m_active; }

private:
    void DrawPreview(EditorContext& context);
    void DrawTabs(EditorContext& context);
    void DrawFileInfo(EditorContext& context, const std::string& path);

    std::vector<std::string> m_open{"src/game.cpp"};
    std::string m_active = "src/game.cpp";
    bool m_select = false; // select m_active's tab in the next frame
};

} // namespace vt::editor
