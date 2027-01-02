#pragma once

// Facade over the GPU scene renderer (Architecture 2.x "Renderer"): owns the GPU scene, mesh pool, draw
// queue, shadows, cone maps, forward pass and tone mapping, plus the frame uniforms and the HDR/depth
// targets, and records a whole frame. Callers (runtime, editor viewport) keep the ECS side: they run
// SceneSync/LightSync and hand the results over.
//
// Frame: Update() (uploads, batches, shadow plan) -> Render() -> submit -> AfterSubmit(). Render records:
//   compute: changed curves and surfaces (GpuGeometry), transform propagation, particle simulation, shadow setup, light
//            clusters, culling (shadow views + early camera)
//   shadow tiles
//   ui occluders: the UI layer first, its opaque rectangles into the depth at the near plane (SetUiDraws)
//   forward (early): what was visible last frame, into HDR + depth
//   compute: Hi-Z pyramid from that depth, late occlusion culling
//   forward (late): what became visible this frame
//   particles (simulated in the first compute pass; ParticleEmitterDraws set with SetParticleDraws)
//   curve lines (CurveDraws set with SetCurveDraws)
//   tone mapping into the target
//   game ui: the UI quads over the tone-mapped image

#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <glm/glm.hpp>
#include <webgpu/webgpu_cpp.h>

#include "gpu/ConemapLibrary.h"
#include "gpu/CurveLineRenderer.h"
#include "gpu/ForwardRenderer.h"
#include "gpu/GpuDrawQueue.h"
#include "gpu/GpuGeometry.h"
#include "gpu/GpuMeshPool.h"
#include "gpu/GpuScene.h"
#include "gpu/HiZPyramid.h"
#include "gpu/LightClusters.h"
#include "gpu/ParticleRenderer.h"
#include "gpu/ShadowRenderer.h"
#include "gpu/ToneMapper.h"
#include "gpu/UiRenderer.h"
#include "render/FrameUniforms.h"
#include "render/MaterialTable.h"
#include "render/RenderPassInfo.h"
#include "render/ShadingModel.h"
#include "render/ShadowAtlas.h"
#include "scene/LightSync.h"
#include "scene/SceneSync.h"

namespace vt {

struct RenderView {
    glm::mat4 view{1.0f};
    glm::mat4 projection{1.0f}; // perspective, depth 0..1 (glm::perspective with GLM_FORCE_DEPTH_ZERO_TO_ONE)
    u32 width = 1;
    u32 height = 1;
    f32 seconds = 0.0f;
    f32 delta = 0.0f;
    u32 frameIndex = 0;
    glm::vec3 ambient{0.02f};
    f32 exposure = 1.0f;
    glm::vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f}; // linear HDR background
    RenderDebugMode debugMode = RenderDebugMode::None; // debug views skip the tone curve
};

struct SceneRendererSettings {
    ShadowSettings shadows{};
    u32 conemapSize = 256;
    bool occlusionCulling = true; // two-pass Hi-Z occlusion culling for the camera
};

class SceneRenderer {
public:
    SceneRenderer(GpuResources& resources, ShaderCompiler& shaders, const IShadingModel& shadingModel,
                  wgpu::TextureFormat outputFormat, const SceneRendererSettings& settings = {});
    ~SceneRenderer();
    VT_NON_MOVABLE(SceneRenderer);

    bool IsValid() const;

    GpuMeshPool& Meshes() { return *m_meshes; }
    // Curves and surfaces: Sync it with the GeometryLibrary before Update.
    GpuGeometry& Geometry() { return *m_geometry; }
    const GpuGeometry& Geometry() const { return *m_geometry; }
    // The game UI the next Render draws: `occlude` writes its opaque rectangles into the depth before the 3D
    // passes (the UI layer renders first, so the scene behind it is skipped); the quads go over the tone-mapped
    // image. An empty list draws no UI.
    void SetUiDraws(const UiDrawList& draws, bool occlude) {
        m_uiDraws = draws;
        m_uiOcclude = occlude;
    }
    UiRenderer& Ui() { return *m_ui; }
    // The particle emitters of this frame (scene/Particles.h): uploads their parameters now; the next Render
    // advances the particles by the draws' delta and draws them (a later Render without new draws only draws).
    void SetParticleDraws(std::span<const ParticleEmitterDraw> draws) { m_particles->Prepare(draws, m_frameUniforms); }
    // Drops every particle (Play stopped, a new scene).
    void ResetParticles() { m_particles->Reset(); }
    void SetParticleFraction(f32 fraction) { m_particles->SetDrawFraction(fraction); }
    // The curves the next Render draws as lines.
    void SetCurveDraws(std::span<const CurveDraw> draws) { m_curveDraws.assign(draws.begin(), draws.end()); }
    ConemapLibrary& Conemaps() { return *m_conemaps; }
    ToneMapper& Tone() { return *m_tone; }
    const GpuMeshPool& Meshes() const { return *m_meshes; }
    const GpuDrawQueue& DrawQueue() const { return *m_drawQueue; }
    // Scene depth of the last Render (Depth32Float, view size): editor overlays test against it.
    const wgpu::TextureView& DepthView() const { return m_depthView; }
    // The frame uniforms of the last Render (engine/render/FrameUniforms.h): overlays bind them.
    const wgpu::Buffer& FrameUniformBuffer() const { return m_frameUniforms; }
    // The frame's passes in recording order.
    std::vector<RenderPassInfo> DescribePasses() const;

    // Uploads the frame's changes. `lights` may be re-planned (shadow tiles are written into it).
    void Update(const SceneSync& sync, LightSync& lights, MaterialTable& materials, bool lightsChanged,
                const RenderView& view);
    void Render(wgpu::CommandEncoder& encoder, const RenderView& view, const wgpu::TextureView& target);
    // Split submissions (diagnostics, on in the editor): Render submits each pass (each compute stage too) on its
    // own, labelled, and continues in a new `encoder`; after a device loss the unfinished one names the pass
    // (GpuResources::DescribeRecentSubmissions). Off: the caller submits the whole frame at once.
    void SetSplitSubmissions(bool split) { m_splitSubmissions = split; }
    bool SplitSubmissions() const { return m_splitSubmissions; }
    // After the encoder passed to Render was submitted: starts pending statistics readbacks.
    void AfterSubmit();

    // Requests the culling statistics of the next Render (asynchronous; see LastVisibleCount).
    void RequestStatistics() { m_statisticsRequested = true; }
    std::optional<u32> LastVisibleCount() const { return m_drawQueue->LastVisibleCount(); }
    // True from RequestStatistics until the answer arrived.
    bool StatisticsPending() const { return m_statisticsRequested || m_drawQueue->ReadbackPending(); }

    u32 RenderableCount() const { return m_scene->RenderableCount(); }
    u32 BatchCount() const { return m_drawQueue->BatchCount(); }
    u32 ShadowViewCount() const { return m_shadows->ViewCount(); }
    const IShadingModel& ShadingModel() const { return m_forward->ShadingModel(); }

private:
    // Split submissions: submits what `encoder` holds as `label` and starts a new encoder.
    void EndPass(wgpu::CommandEncoder& encoder, const char* label);
    void EnsureTargets(u32 width, u32 height);

    GpuResources& m_resources;
    ShadowPlanner m_shadowPlanner;
    f32 m_plannedNear = 0.0f;
    std::unique_ptr<GpuScene> m_scene;
    std::unique_ptr<GpuMeshPool> m_meshes;
    std::unique_ptr<GpuDrawQueue> m_drawQueue;
    std::unique_ptr<ShadowRenderer> m_shadows;
    std::unique_ptr<ConemapLibrary> m_conemaps;
    std::unique_ptr<LightClusters> m_clusters;
    std::unique_ptr<HiZPyramid> m_hiz;
    bool m_occlusion = true;
    std::unique_ptr<ForwardRenderer> m_forward;
    std::unique_ptr<ToneMapper> m_tone;
    std::unique_ptr<GpuGeometry> m_geometry;
    std::unique_ptr<CurveLineRenderer> m_lines;
    std::unique_ptr<ParticleRenderer> m_particles;
    bool m_splitSubmissions = false;
    std::vector<CurveDraw> m_curveDraws;
    std::unique_ptr<UiRenderer> m_ui;
    UiDrawList m_uiDraws;
    bool m_uiOcclude = false;
    wgpu::Buffer m_frameUniforms;
    wgpu::Texture m_hdr;
    wgpu::TextureView m_hdrView;
    wgpu::Texture m_depth;
    wgpu::TextureView m_depthView;
    u32 m_width = 0;
    u32 m_height = 0;
    bool m_statisticsRequested = false;
    RenderDebugMode m_debugMode = RenderDebugMode::None; // of the last Render (DescribePasses)
};

} // namespace vt
