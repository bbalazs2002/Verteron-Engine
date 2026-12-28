#pragma once

// The web editor application: GPU context, scene renderer, ImGui (imgui_impl_wgpu + ImGuiPlatform), the
// editor shell and panels, and lazy redraw (Architecture 12.6): a frame is built only after input, while
// something is animating (Play mode, camera flight, live panels) or while a GPU answer is outstanding.
// Without changes the canvas is left alone and the browser keeps showing the last image.

#include <memory>

#include <webgpu/webgpu_cpp.h>

#include "app/ViewportRenderer.h"
#include "asset/AssetCatalog.h"
#include "core/EditorContext.h"
#include "core/EditorShell.h"
#include "core/ImGuiPlatform.h"
#include "core/LogCapture.h"
#include "core/PanelRegistry.h"
#include "demo/DemoScene.h"
#include "ecs/ComponentRegistry.h"
#include "ecs/World.h"
#include "gpu/GpuContext.h"
#include "gpu/GpuResources.h"
#include "gpu/ModelUploader.h"
#include "gpu/SceneRenderer.h"
#include "gpu/ShaderCompiler.h"
#include "platform/Application.h"
#include "render/MaterialTable.h"
#include "render/ShadingModel.h"
#include "scene/LightSync.h"
#include "scene/SceneSync.h"
#include "shader/EmbeddedShaders.h"

namespace vt::editor {

class EditorSelfTest;

class EditorApp final : public IApplication {
public:
    EditorApp();
    ~EditorApp() override;

    bool Init(u32 width, u32 height) override;
    bool Frame(const FrameInfo& frame) override;
    void OnEvent(const Event& event) override;
    void Shutdown() override;
    bool CapturesKeyboard() const override { return m_imguiReady; }

private:
    bool CreateEditor();
    void CreateBrandTexture();
    void LoadDemoScene();
    void NewScene();
    void RequestRedraw(u32 frames = 3) { m_redrawFrames = std::max(m_redrawFrames, frames); }
    // After input the UI keeps redrawing for a short while: ImGui animates with time (modal background
    // fade, tooltip delay, blinking), which would otherwise stall until the next input.
    void KeepRedrawing() { m_redrawUntil = m_now + kInputRedrawSeconds; }
    static constexpr f64 kInputRedrawSeconds = 0.75;

    GpuContext m_gpu;
    ComponentRegistry m_registry;
    std::unique_ptr<World> m_world;
    std::unique_ptr<SceneSync> m_sync;
    std::unique_ptr<LightSync> m_lights;
    MaterialTable m_materials;
    BlinnPhongShadingModel m_shadingModel;
    AssetCatalog m_catalog;
    DemoScene m_demo;

    EngineShaderSource m_shaderSource;
    std::unique_ptr<GpuResources> m_resources;
    std::unique_ptr<ShaderCompiler> m_shaders;
    std::unique_ptr<SceneRenderer> m_renderer;
    std::unique_ptr<ModelUploader> m_uploader;
    std::unique_ptr<ViewportRenderer> m_viewport;

    std::shared_ptr<LogBuffer> m_log;
    std::unique_ptr<EditorContext> m_context;
    PanelRegistry m_panels;
    std::unique_ptr<EditorShell> m_shell;
    ImGuiPlatform m_platform;
    std::unique_ptr<EditorSelfTest> m_selfTest;
    wgpu::Texture m_brandTexture;
    wgpu::TextureView m_brandView;

    u32 m_width = 1;
    u32 m_height = 1;
    u32 m_redrawFrames = 3;
    f64 m_now = 0.0;
    f64 m_redrawUntil = 0.0;
    bool m_imguiReady = false;
    bool m_failureReported = false;
    bool m_loggedReady = false;
    u64 m_drawnFrames = 0;
};

} // namespace vt::editor
