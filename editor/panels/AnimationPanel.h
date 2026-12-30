#pragma once

// Keyframe animation of the selection (docs/Architecture.md 5.8): the clip of the Animator on the selected
// entity or its nearest ancestor, a preview time (scrubbing applies the clip to the scene in Edit mode), keys
// for the selected entity's transform or any animatable field, and the tracks with their keys on a small
// timeline. Clip edits are undoable.

#include "core/IEditorPanel.h"

namespace vt::editor {

class AnimationPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"animation", "Animation", DockSlot::Bottom, true}; }
    void OnGui(EditorContext& context) override;

private:
    void DrawNoAnimator(EditorContext& context, Entity selected);
    void DrawKeyButtons(EditorContext& context, u32 clip, Entity root, Entity selected);
    void DrawTracks(EditorContext& context, u32 clip, Entity root);
    // Scrubbing: applies the clip at the preview time (Edit mode only).
    void Preview(EditorContext& context, u32 clip, Entity root);

    f32 m_time = 0.0f;   // preview time in seconds
    u32 m_clip = 0;      // the clip m_time belongs to (a new clip starts at 0)
};

} // namespace vt::editor
