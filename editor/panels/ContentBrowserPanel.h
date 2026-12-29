#pragma once

// The assets of the project: models (imported OBJ), shapes (primitive prototypes) and materials, as cards.
// Double click (or the Add button) creates an instance under the selected entity's parent level; models and
// shapes can also be dragged into the Outliner or the Viewport. Files and All files are the file manager
// (FileManagerView): the working copy in a server project, a sample project in the demo.

#include "core/IEditorPanel.h"
#include "panels/FileManagerView.h"

namespace vt::editor {

class ContentBrowserPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"content", "Content Browser", DockSlot::Bottom, true}; }
    void OnGui(EditorContext& context) override;
    void OnEvent(EditorContext& context, const EditorEvent& event) override;

private:
    int m_section = 0; // 0 models, 1 shapes, 2 materials, 3 files (folders), 4 all files
    FileManagerView m_fileManager;
};

} // namespace vt::editor
