#include "gpu/SceneRenderer.h"

#include "render/FrameUniforms.h"

namespace vt {

namespace {
constexpr wgpu::TextureFormat kHdrFormat = wgpu::TextureFormat::RGBA16Float;
constexpr wgpu::TextureFormat kDepthFormat = wgpu::TextureFormat::Depth32Float;

f32 NearPlane(const glm::mat4& projection) {
    return projection[3][2] / projection[2][2];
}
} // namespace

SceneRenderer::SceneRenderer(GpuResources& resources, ShaderCompiler& shaders, const IShadingModel& shadingModel,
                             wgpu::TextureFormat outputFormat, const SceneRendererSettings& settings)
    : m_resources(resources), m_shadowPlanner(settings.shadows), m_occlusion(settings.occlusionCulling) {
    m_scene = std::make_unique<GpuScene>(resources, shaders);
    m_meshes = std::make_unique<GpuMeshPool>(resources);
    m_drawQueue = std::make_unique<GpuDrawQueue>(resources, shaders);
    m_shadows = std::make_unique<ShadowRenderer>(resources, shaders, *m_drawQueue, m_shadowPlanner.Settings());
    m_conemaps = std::make_unique<ConemapLibrary>(resources, shaders, settings.conemapSize);
    m_clusters = std::make_unique<LightClusters>(resources, shaders);
    m_hiz = std::make_unique<HiZPyramid>(resources, shaders);
    m_forward = std::make_unique<ForwardRenderer>(resources, shaders, *m_drawQueue, *m_shadows, *m_conemaps,
                                                  *m_clusters, shadingModel, kHdrFormat, kDepthFormat);
    m_tone = std::make_unique<ToneMapper>(resources, shaders, outputFormat);
    m_geometry = std::make_unique<GpuGeometry>(resources, shaders, *m_meshes);
    m_lines = std::make_unique<CurveLineRenderer>(resources, shaders, kHdrFormat, kDepthFormat);
    m_particles = std::make_unique<ParticleRenderer>(resources, shaders, kHdrFormat, kDepthFormat);
    m_ui = std::make_unique<UiRenderer>(resources, shaders, outputFormat, kDepthFormat);

    wgpu::BufferDescriptor uniforms;
    uniforms.label = "frame uniforms";
    uniforms.size = sizeof(FrameUniforms);
    uniforms.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_frameUniforms = resources.Device().CreateBuffer(&uniforms);
}

SceneRenderer::~SceneRenderer() {
    m_hdrView = nullptr;
    m_depthView = nullptr;
    m_resources.Retire(std::move(m_hdr));
    m_resources.Retire(std::move(m_depth));
    m_resources.Retire(std::move(m_frameUniforms));
    m_ui.reset();
    m_particles.reset();
    m_lines.reset();
    m_geometry.reset(); // releases its meshes from the pool
    m_tone.reset();
    m_forward.reset();
    m_hiz.reset();
    m_clusters.reset();
    m_conemaps.reset();
    m_shadows.reset();
    m_drawQueue.reset();
    m_meshes.reset();
    m_scene.reset();
}

bool SceneRenderer::IsValid() const {
    return m_scene->IsValid() && m_drawQueue->IsValid() && m_shadows->IsValid() && m_conemaps->IsValid() &&
           m_forward->IsValid() && m_tone->IsValid() && m_ui->IsValid() && m_clusters->IsValid() && m_hiz->IsValid() &&
           m_geometry->IsValid() && m_lines->IsValid() && m_particles->IsValid();
}

void SceneRenderer::EnsureTargets(u32 width, u32 height) {
    if (m_hdr && width == m_width && height == m_height) {
        return;
    }
    m_hdrView = nullptr;
    m_depthView = nullptr;
    m_resources.Retire(std::move(m_hdr));
    m_resources.Retire(std::move(m_depth));
    const wgpu::Device& device = m_resources.Device();
    wgpu::TextureDescriptor descriptor;
    descriptor.size = {width, height, 1};
    descriptor.label = "scene hdr";
    descriptor.format = kHdrFormat;
    descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    m_hdr = device.CreateTexture(&descriptor);
    m_hdrView = m_hdr.CreateView();
    descriptor.label = "scene depth";
    descriptor.format = kDepthFormat;
    descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    m_depth = device.CreateTexture(&descriptor);
    m_depthView = m_depth.CreateView();
    m_hiz->Resize(width, height, m_depthView);
    m_width = width;
    m_height = height;
}

void SceneRenderer::Update(const SceneSync& sync, LightSync& lights, MaterialTable& materials, bool lightsChanged,
                           const RenderView& view) {
    EnsureTargets(view.width, view.height);
    const f32 nearPlane = NearPlane(view.projection);
    if (lightsChanged || nearPlane != m_plannedNear) {
        m_shadowPlanner.Plan(lights.MutableLights(), nearPlane);
        m_shadows->SetPlan(m_shadowPlanner.Views(), lights.Lights());
        m_plannedNear = nearPlane;
        lightsChanged = true;
    }
    m_scene->Upload(sync);
    m_meshes->Flush();
    m_drawQueue->Update(sync, *m_scene, *m_meshes, m_frameUniforms, m_shadows->Views(), m_shadows->ViewCount(),
                        *m_hiz, m_occlusion);
    m_shadows->Update(*m_scene, m_frameUniforms);
    m_forward->Update(lights.Lights(), lightsChanged, materials);
    m_clusters->Update(m_forward->Lights(), static_cast<u32>(lights.Lights().size()), *m_scene, m_frameUniforms);
}

std::vector<RenderPassInfo> SceneRenderer::DescribePasses() const {
    const bool occlusion = m_drawQueue->OcclusionEnabled();
    const bool lights = DebugModeUsesLights(m_debugMode);
    const bool shadows = DebugModeUsesShadows(m_debugMode);
    return {
        {"Geometry evaluation", true, "changed curves (64) and surfaces (8x8) only", true},
        {"Transform propagation", true, "per hierarchy level, workgroup 64", true},
        {"Particle simulation", true, "per emitter, one invocation per particle, workgroup 64", m_particles->HasDraws()},
        {"Shadow setup", true, "cascades, spot and cube-face views, workgroup 32", shadows},
        {"Light clusters", true, "16x9x24 clusters, workgroup 64", lights},
        {"Culling (early)", true, shadows ? "frustum + last frame's visibility, workgroup 64" : "camera only, workgroup 64", true},
        {"Shadow tiles", false, "Depth32Float atlas, indirect draws", shadows},
        {"UI occluders", false, "opaque UI rectangles into the depth (near plane)", m_uiOcclude && !m_uiDraws.occluders.empty()},
        {"Forward (early)", false, "rgba16float HDR + Depth32Float", true},
        {"Hi-Z build", true, "depth pyramid, workgroup 8x8", occlusion},
        {"Culling (late)", true, "occlusion against Hi-Z, workgroup 64", occlusion},
        {"Forward (late)", false, "newly visible instances", occlusion},
        {"Particles", false, "camera-facing quads, additive or alpha, depth-tested", m_particles->HasDraws()},
        {"Curve lines", false, "instanced quads, constant pixel width", !m_curveDraws.empty()},
        {"Tone mapping", false, "exposure, ACES fit, output format", true},
        {"Game UI", false, "rounded rectangles and SDF text, premultiplied alpha", !m_uiDraws.Empty()},
    };
}

void SceneRenderer::EndPass(wgpu::CommandEncoder& encoder, const char* label) {
    if (!m_splitSubmissions) {
        return;
    }
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources.Submit(&commands, 1, label);
    encoder = m_resources.Device().CreateCommandEncoder();
}

void SceneRenderer::Render(wgpu::CommandEncoder& encoder, const RenderView& view,
                           const wgpu::TextureView& target) {
    EnsureTargets(view.width, view.height);
    const FrameUniforms uniforms = FrameUniforms::Make(
        view.view, view.projection, {static_cast<f32>(view.width), static_cast<f32>(view.height)}, view.seconds,
        view.delta, static_cast<f32>(view.frameIndex), view.ambient, view.debugMode);
    m_resources.Queue().WriteBuffer(m_frameUniforms, 0, &uniforms, sizeof(uniforms));
    // Views without lights or shadows (debug views, the cheap "No materials" view) skip that GPU work.
    m_debugMode = view.debugMode;
    const bool lights = DebugModeUsesLights(view.debugMode);
    const bool shadows = DebugModeUsesShadows(view.debugMode);
    m_tone->SetExposure(view.exposure,
                        IsLitDebugMode(view.debugMode) ? ToneCurve::AcesFit : ToneCurve::Clamp);

    m_lines->Prepare(m_curveDraws, *m_geometry, m_frameUniforms);
    m_ui->Prepare(m_uiDraws, view.width, view.height, m_uiOcclude);
    if (m_splitSubmissions) {
        // One compute pass and submission per stage (the same order as below).
        const auto stage = [&](const char* label, auto&& record) {
            wgpu::ComputePassDescriptor descriptor;
            descriptor.label = label;
            const wgpu::ComputePassEncoder compute = encoder.BeginComputePass(&descriptor);
            record(compute);
            compute.End();
            EndPass(encoder, label);
        };
        stage("compute: geometry, transforms", [&](const wgpu::ComputePassEncoder& compute) {
            m_geometry->Evaluate(compute);
            m_scene->Propagate(compute);
        });
        stage("compute: particle simulation", [&](const wgpu::ComputePassEncoder& compute) { m_particles->Simulate(compute); });
        if (shadows) {
            stage("compute: shadow setup", [&](const wgpu::ComputePassEncoder& compute) { m_shadows->Setup(compute); });
        }
        if (lights) {
            stage("compute: light clusters", [&](const wgpu::ComputePassEncoder& compute) { m_clusters->Build(compute); });
        }
        stage("compute: culling", [&](const wgpu::ComputePassEncoder& compute) { m_drawQueue->Cull(compute, shadows); });
    } else {
        wgpu::ComputePassDescriptor descriptor;
        descriptor.label = "scene compute";
        const wgpu::ComputePassEncoder compute = encoder.BeginComputePass(&descriptor);
        m_geometry->Evaluate(compute);
        m_scene->Propagate(compute);
        m_particles->Simulate(compute);
        if (shadows) {
            m_shadows->Setup(compute);
        }
        if (lights) {
            m_clusters->Build(compute);
        }
        m_drawQueue->Cull(compute, shadows);
        compute.End();
    }
    if (shadows) {
        m_shadows->Render(encoder, *m_drawQueue, *m_meshes);
        EndPass(encoder, "shadow maps");
    }

    // The UI layer first: opaque UI rectangles take the near plane in the depth, so the 3D passes below skip the
    // scene behind them (early depth test, and the Hi-Z culls what they hide completely).
    const bool uiOccluders = m_ui->HasOccluders();
    if (uiOccluders) {
        wgpu::RenderPassDepthStencilAttachment uiDepth;
        uiDepth.view = m_depthView;
        uiDepth.depthLoadOp = wgpu::LoadOp::Clear;
        uiDepth.depthStoreOp = wgpu::StoreOp::Store;
        uiDepth.depthClearValue = 1.0f;
        wgpu::RenderPassDescriptor uiPass;
        uiPass.label = "ui occluders";
        uiPass.depthStencilAttachment = &uiDepth;
        const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&uiPass);
        m_ui->RenderOccluders(render);
        render.End();
        EndPass(encoder, "ui occluders");
    }

    // Early pass: what was visible last frame (everything in the frustum without occlusion culling).
    wgpu::RenderPassColorAttachment color;
    color.view = m_hdrView;
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {static_cast<f64>(view.clearColor.r), static_cast<f64>(view.clearColor.g),
                        static_cast<f64>(view.clearColor.b), static_cast<f64>(view.clearColor.a)};
    wgpu::RenderPassDepthStencilAttachment depth;
    depth.view = m_depthView;
    depth.depthLoadOp = uiOccluders ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
    depth.depthStoreOp = wgpu::StoreOp::Store;
    depth.depthClearValue = 1.0f;
    wgpu::RenderPassDescriptor pass;
    pass.label = "forward early";
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    pass.depthStencilAttachment = &depth;
    {
        const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&pass);
        m_forward->Render(render, *m_drawQueue, *m_meshes, 0);
        render.End();
        EndPass(encoder, "forward early (with the browser's indirect draw validation)");
    }

    if (m_drawQueue->OcclusionEnabled()) {
        {
            wgpu::ComputePassDescriptor descriptor;
            descriptor.label = "compute: hi-z, late culling";
            const wgpu::ComputePassEncoder compute = encoder.BeginComputePass(&descriptor);
            m_hiz->Build(compute);
            m_drawQueue->CullLate(compute);
            compute.End();
            EndPass(encoder, "compute: hi-z, late culling");
        }
        // Late pass: what became visible, on top of the early pass.
        color.loadOp = wgpu::LoadOp::Load;
        depth.depthLoadOp = wgpu::LoadOp::Load;
        depth.depthStoreOp = wgpu::StoreOp::Store; // editor overlays (grid, gizmo depth) read it
        pass.label = "forward late";
        const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&pass);
        m_forward->Render(render, *m_drawQueue, *m_meshes, m_drawQueue->LateView());
        render.End();
        EndPass(encoder, "forward late");
    }
    if (m_particles->HasDraws()) {
        wgpu::RenderPassColorAttachment particleColor;
        particleColor.view = m_hdrView;
        particleColor.loadOp = wgpu::LoadOp::Load;
        particleColor.storeOp = wgpu::StoreOp::Store;
        wgpu::RenderPassDepthStencilAttachment particleDepth;
        particleDepth.view = m_depthView;
        particleDepth.depthReadOnly = true;
        particleDepth.depthClearValue = 1.0f; // unused (read-only), but the browser binding rejects the NaN default
        wgpu::RenderPassDescriptor particlePass;
        particlePass.label = "particles";
        particlePass.colorAttachmentCount = 1;
        particlePass.colorAttachments = &particleColor;
        particlePass.depthStencilAttachment = &particleDepth;
        const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&particlePass);
        m_particles->Render(render);
        render.End();
        EndPass(encoder, "particles");
    }
    if (m_lines->HasDraws()) {
        wgpu::RenderPassColorAttachment lineColor;
        lineColor.view = m_hdrView;
        lineColor.loadOp = wgpu::LoadOp::Load;
        lineColor.storeOp = wgpu::StoreOp::Store;
        wgpu::RenderPassDepthStencilAttachment lineDepth;
        lineDepth.view = m_depthView;
        lineDepth.depthReadOnly = true;
        lineDepth.depthClearValue = 1.0f; // unused (read-only), but the browser binding rejects the NaN default
        wgpu::RenderPassDescriptor linePass;
        linePass.label = "curve lines";
        linePass.colorAttachmentCount = 1;
        linePass.colorAttachments = &lineColor;
        linePass.depthStencilAttachment = &lineDepth;
        const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&linePass);
        m_lines->Render(render);
        render.End();
        EndPass(encoder, "curve lines");
    }
    if (m_statisticsRequested) {
        m_drawQueue->RequestVisibleCount(encoder);
        m_statisticsRequested = false;
    }
    m_tone->Render(encoder, m_hdrView, target);
    if (m_ui->HasQuads()) {
        wgpu::RenderPassColorAttachment uiColor;
        uiColor.view = target;
        uiColor.loadOp = wgpu::LoadOp::Load;
        uiColor.storeOp = wgpu::StoreOp::Store;
        wgpu::RenderPassDescriptor uiPass;
        uiPass.label = "game ui";
        uiPass.colorAttachmentCount = 1;
        uiPass.colorAttachments = &uiColor;
        const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&uiPass);
        m_ui->RenderQuads(render);
        render.End();
    }
}

void SceneRenderer::AfterSubmit() {
    m_drawQueue->BeginReadback();
}

} // namespace vt
