#pragma once

// Scene hierarchy: tree of the scene nodes with type tags, multi-selection (Ctrl toggles, Shift adds),
// drag and drop reparenting, rename (double click or F2), context menu (create, duplicate, delete) and a
// name filter.

#include <string>

#include "core/IEditorPanel.h"

namespace vt::editor {

class OutlinerPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"outliner", "Outliner", DockSlot::Left, true}; }
    void OnGui(EditorContext& context) override;
    void OnEvent(EditorContext& context, const EditorEvent& event) override;

private:
    void DrawEye(EditorContext& context, Entity entity, bool hidden, f32 rowTop, f32 size);
    void DrawNode(EditorContext& context, Entity entity, bool filtering);
    void DrawContextMenu(EditorContext& context, Entity entity);
    // Drag source, drop target and context menu of the row item drawn last (the tree node itself: the type
    // tag and the eye button come after it and must not take these over).
    void DrawRowInteractions(EditorContext& context, Entity entity, const std::string& name);
    bool MatchesFilter(EditorContext& context, Entity entity) const;
    void BeginRename(EditorContext& context, Entity entity);

    std::string m_filter;
    Entity m_renaming;
    char m_renameBuffer[64] = {};
    bool m_focusRename = false;
    Entity m_scrollTo;
};

} // namespace vt::editor
