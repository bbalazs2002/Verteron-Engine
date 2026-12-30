#pragma once

// The scene through a camera: the selected camera entity, else the scene's active camera (the one the game
// starts with). The image keeps the viewport's aspect ratio and is rendered only while this panel shows it.

#include "core/IEditorPanel.h"

namespace vt::editor {

class CameraPreviewPanel final : public IEditorPanel {
public:
    PanelInfo Info() const override { return {"camera_preview", "Camera Preview", DockSlot::LeftBottom, true}; }
    void OnGui(EditorContext& context) override;
};

} // namespace vt::editor
