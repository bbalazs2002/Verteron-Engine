#pragma once

// GPU side of the editor viewport (implements IViewportRenderer): renders the scene with the
// SceneRenderer into a texture the Viewport panel shows, then the editor passes over it:
//   entity ids  (rg32uint, the camera's visible instances; click picking and the outline)
//   overlay     (ground grid depth-tested against the scene, selection outline)
// Lazy (Architecture 12.6): a new image is rendered only when the scene, the camera, the selection, the
// view options or the size changed, or in Play mode.

#include <memory>
#include <optional>

#include <webgpu/webgpu_cpp.h>

#include "core/EditorContext.h"
#include "gpu/GpuResources.h"
#include "gpu/SceneRenderer.h"
#include "gpu/ShaderCompiler.h"
#include "scene/LightSync.h"
#include "scene/SceneSync.h"

namespace vt::editor {

struct ViewportFrame {
    f32 seconds = 0.0f;
    f32 delta = 0.0f;
    bool sceneChanged = false;  // SceneSync reported changes this frame
    bool lightsChanged = false; // LightSync reported changes this frame
};

class ViewportRenderer final : public IViewportRenderer {
public:
    ViewportRenderer(GpuResources& resources, ShaderCompiler& shaders, SceneRenderer& scene, SceneSync& sync,
                     LightSync& lights, MaterialTable& materials, wgpu::TextureFormat format);
    ~ViewportRenderer() override;
    VT_NON_MOVABLE(ViewportRenderer);

    bool IsValid() const { return m_pickPipeline && m_gridPipeline && m_outlinePipeline; }

    // Records the viewport image into `encoder` if anything changed. Returns true if it recorded work.
    bool Render(const wgpu::CommandEncoder& encoder, const EditorContext& context, const ViewportFrame& frame);
    // After the encoder was submitted: starts the asynchronous readbacks (pick, statistics).
    void AfterSubmit();
    // After the UI frame that used the previous image was submitted.
    void EndFrame() { m_previousView = nullptr; m_previousTexture = nullptr; }
    // True while an answer is outstanding (the editor keeps polling with frames).
    bool Busy() const;

    // IViewportRenderer
    void SetSize(u32 width, u32 height) override;
    u32 Width() const override { return m_requestedWidth; }
    u32 Height() const override { return m_requestedHeight; }
    bool HasImage() const override { return m_rendered && m_width == m_requestedWidth && m_height == m_requestedHeight; }
    ImTextureID Texture() const override;
    void RequestPick(u32 x, u32 y) override;
    std::optional<Entity> TakePickResult() override;
    void Invalidate() override { m_invalidated = true; }
    std::string_view BackendName() const override { return "WebGPU"; }
    std::vector<RenderPassInfo> Passes() const override;
    u32 RenderableCount() const override { return m_scene.RenderableCount(); }
    std::optional<u32> VisibleCount() const override { return m_scene.LastVisibleCount(); }

private:
    struct Pick;
    void EnsureTargets();
    void RecordIds(const wgpu::CommandEncoder& encoder);
    void RecordOverlay(const wgpu::CommandEncoder& encoder, const EditorContext& context);
    void RecordPickCopy(const wgpu::CommandEncoder& encoder);

    GpuResources& m_resources;
    SceneRenderer& m_scene;
    SceneSync& m_sync;
    LightSync& m_lights;
    MaterialTable& m_materials;
    wgpu::TextureFormat m_format;

    wgpu::RenderPipeline m_pickPipeline;
    wgpu::BindGroupLayout m_overlayLayout;
    wgpu::RenderPipeline m_gridPipeline;
    wgpu::RenderPipeline m_outlinePipeline;
    wgpu::Buffer m_overlayUniforms;
    wgpu::BindGroup m_overlayGroup;

    wgpu::Texture m_color;
    wgpu::TextureView m_colorView;
    wgpu::Texture m_ids;
    wgpu::TextureView m_idsView;
    wgpu::Texture m_idDepth;
    wgpu::TextureView m_idDepthView;
    wgpu::Texture m_previousTexture; // kept until the UI frame that showed it was submitted
    wgpu::TextureView m_previousView;
    u32 m_width = 0;
    u32 m_height = 0;
    u32 m_requestedWidth = 1;
    u32 m_requestedHeight = 1;

    std::shared_ptr<Pick> m_pick;
    bool m_invalidated = true;
    bool m_rendered = false;
    u64 m_cameraRevision = ~0ull;
    u64 m_selectionRevision = ~0ull;
    RenderDebugMode m_debugMode = RenderDebugMode::None;
    bool m_grid = true;
    bool m_gameView = false; // rendered through the scene's camera (EditorContext::GameViewActive)
    u32 m_frameIndex = 0;
};

} // namespace vt::editor
