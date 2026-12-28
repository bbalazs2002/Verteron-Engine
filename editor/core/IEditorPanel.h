#pragma once

// A dockable editor panel (Architecture 12.1). New panels implement this interface and are registered in
// the PanelRegistry; no existing code changes. Panels communicate only through the EditorContext (shared
// state, undoable commands) and editor events.

#include <string_view>

#include "core/EditorContext.h"
#include "core/EditorEvents.h"

namespace vt::editor {

// Where a panel goes in the default layout (docs/design/VisualDesign.md section 2).
enum class DockSlot : u8 { Left, LeftBottom, Center, Bottom, Right };

// When the panel needs the editor to redraw without input (lazy redraw, Architecture 12.6).
enum class RedrawPolicy : u8 {
    OnInput,   // only after input or events (default)
    Continuous // every frame while visible (e.g. live statistics)
};

struct PanelInfo {
    std::string_view id;    // stable id (ImGui window name and settings key)
    std::string_view title; // shown in the tab and the Window menu
    DockSlot slot = DockSlot::Center;
    bool openByDefault = true;
};

class IEditorPanel {
public:
    virtual ~IEditorPanel() = default;
    virtual PanelInfo Info() const = 0;
    // Draws the panel's contents (the window is already begun).
    virtual void OnGui(EditorContext& context) = 0;
    virtual RedrawPolicy Redraw() const { return RedrawPolicy::OnInput; }
    virtual void OnEvent(EditorContext& context, const EditorEvent& event) {
        (void)context;
        (void)event;
    }
    // Window flags (e.g. no padding for the viewport).
    virtual int WindowFlags() const { return 0; }
    virtual bool NoPadding() const { return false; }
};

} // namespace vt::editor
