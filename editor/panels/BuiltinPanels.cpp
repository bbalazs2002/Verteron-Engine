#include "panels/BuiltinPanels.h"

#include "panels/AnimationPanel.h"
#include "panels/CameraPreviewPanel.h"
#include "panels/CodeEditorPanel.h"
#include "panels/ComputePassesPanel.h"
#include "panels/ContentBrowserPanel.h"
#include "panels/DetailsPanel.h"
#include "panels/GpuMonitorPanel.h"
#include "panels/OutlinerPanel.h"
#include "panels/InputPanel.h"
#include "panels/OutputLogPanel.h"
#include "panels/PhysicsPanel.h"
#include "panels/SettingsPanel.h"
#include "panels/UploadsPanel.h"
#include "panels/ViewportPanel.h"

namespace vt::editor {

void RegisterBuiltinPanels(PanelRegistry& registry, std::shared_ptr<LogBuffer> log) {
    registry.Register<OutlinerPanel>();
    registry.Register<ComputePassesPanel>();
    registry.Register<CameraPreviewPanel>();
    registry.Register<GpuMonitorPanel>();
    registry.Register<ViewportPanel>();
    registry.Register<ContentBrowserPanel>();
    registry.Register<OutputLogPanel>(std::move(log));
    registry.Register<DetailsPanel>();
    registry.Register<SettingsPanel>();
    registry.Register<PhysicsPanel>();
    registry.Register<InputPanel>();
    registry.Register<CodeEditorPanel>();
    registry.Register<UploadsPanel>();
    registry.Register<AnimationPanel>();
}

} // namespace vt::editor
