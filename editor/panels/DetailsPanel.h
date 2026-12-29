#pragma once

// Inspector of the primary selection: every component with its reflected fields (Architecture 5.5:
// reflection drives the inspector). Edits are undoable; drags merge into one undo step. Add/remove
// components; enum, colour and asset fields get dedicated widgets.

#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "core/IEditorPanel.h"
#include "panels/GeometryDetails.h"

namespace vt::editor {

class DetailsPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"details", "Details", DockSlot::Right, true}; }
    void OnGui(EditorContext& context) override;

private:
    // Draws one component; returns true if its bytes in `buffer` were changed this frame.
    void DrawComponent(EditorContext& context, Entity entity, ComponentId id);
    // Draws one field of `data`; sets `continuous` for drag-type widgets.
    bool DrawField(EditorContext& context, const FieldInfo& field, u8* data, bool& continuous, bool& finished);
    void DrawAddComponent(EditorContext& context, Entity entity);

    GeometryDetails m_geometry;
    std::vector<u8> m_buffer;
    // Euler angles shown for quaternion fields while they are edited (avoids jumps between equivalent angles).
    std::unordered_map<u64, glm::vec3> m_euler;
};

} // namespace vt::editor
