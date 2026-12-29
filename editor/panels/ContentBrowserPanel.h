#pragma once

// The assets of the project: models (imported OBJ), shapes (primitive prototypes) and materials, as cards.
// Double click (or the Add button) creates an instance under the selected entity's parent level; models and
// shapes can also be dragged into the Outliner or the Viewport. Inside a server project the Files section
// lists the working copy: text files open in the code editor, OBJ files add their model. In the demo it lists
// a sample project (DemoProject.h): text files open read-only in the Code Editor panel.

#include <string>
#include <vector>

#include "core/IEditorPanel.h"

namespace vt::editor {

class ContentBrowserPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"content", "Content Browser", DockSlot::Bottom, true}; }
    void OnGui(EditorContext& context) override;

private:
    struct FileEntry {
        std::string path; // relative to the project root, "/" separated
        u64 size = 0;
    };
    void DrawFiles(EditorContext& context);
    void ListFiles(const EditorContext& context);

    int m_section = 0; // 0 models, 1 shapes, 2 materials, 3 files
    std::vector<FileEntry> m_files;
    u64 m_filesRevision = ~0ull;
    char m_filter[64] = {};
};

} // namespace vt::editor
