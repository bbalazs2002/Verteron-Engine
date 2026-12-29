#pragma once

// Editor-wide events (Architecture 12.1): panels do not know each other and communicate through these.
// Posted events are delivered to every panel at the start of the next editor frame.

#include <string>
#include <variant>
#include <vector>

#include "core/EditorTypes.h"
#include "ecs/Entity.h"

namespace vt::editor {

struct SceneReplacedEvent {};                // a new scene was loaded (references to old entities are gone)
struct ModeChangedEvent { EditorMode mode; };
struct FocusEntityEvent { Entity entity; };  // frame this entity in the viewport
struct RenameEntityEvent { Entity entity; }; // start renaming in the Outliner
struct PreviewFileEvent { std::string path; }; // show a file in the Code Editor panel (demo text, file details)
struct BrowseFolderEvent { std::string folder; }; // show this folder in Content Browser > Files
struct MaximizePanelEvent { std::string panel; };  // maximize this panel (its id), or restore it if it is

using EditorEvent = std::variant<SceneReplacedEvent, ModeChangedEvent, FocusEntityEvent, RenameEntityEvent,
                                 PreviewFileEvent, BrowseFolderEvent, MaximizePanelEvent>;

class EventQueue {
public:
    void Post(EditorEvent event) { m_pending.push_back(event); }
    // Moves the pending events out (events posted while handling them wait for the next frame).
    std::vector<EditorEvent> Take() {
        std::vector<EditorEvent> events;
        events.swap(m_pending);
        return events;
    }

private:
    std::vector<EditorEvent> m_pending;
};

} // namespace vt::editor
