#pragma once

// The assets of the project: models (imported OBJ), shapes (primitive prototypes) and materials, as cards.
// Double click (or the Add button) creates an instance under the selected entity's parent level; models and
// shapes can also be dragged into the Outliner or the Viewport.

#include "core/IEditorPanel.h"

namespace vt::editor {

class ContentBrowserPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"content", "Content Browser", DockSlot::Bottom, true}; }
    void OnGui(EditorContext& context) override;

private:
    int m_section = 0; // 0 models, 1 shapes, 2 materials
};

} // namespace vt::editor
