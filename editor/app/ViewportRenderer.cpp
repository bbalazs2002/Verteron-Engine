#include "app/ViewportRenderer.h"

#include <algorithm>
#include <cstring>

#include "core/Log.h"
#include "geometry/MeshPacking.h"

namespace vt::editor {

namespace {

constexpr wgpu::TextureFormat kIdFormat = wgpu::TextureFormat::RG32Uint;
constexpr wgpu::TextureFormat kDepthFormat = wgpu::TextureFormat::Depth32Float;

// Matches `struct Overlay` in engine/shaders/editor/overlay.wgsl (336 bytes).
struct OverlayUniforms {
    f32 outline[4];
    f32 grid[4];
    f32 axisX[4];
    f32 axisZ[4];
    u32 flags[4];
    u32 selected[64];
};
static_assert(sizeof(OverlayUniforms) == 336);

// Display-space colours (the viewport target holds tone-mapped, display-encoded values).
void Color(f32 out[4], u32 rgb, f32 alpha) {
    out[0] = static_cast<f32>((rgb >> 16) & 0xFF) / 255.0f;
    out[1] = static_cast<f32>((rgb >> 8) & 0xFF) / 255.0f;
    out[2] = static_cast<f32>(rgb & 0xFF) / 255.0f;
    out[3] = alpha;
}

wgpu::Texture CreateTexture(const wgpu::Device& device, const char* label, u32 width, u32 height,
                            wgpu::TextureFormat format, wgpu::TextureUsage usage) {
    wgpu::TextureDescriptor descriptor;
    descriptor.label = label;
    descriptor.size = {width, height, 1};
    descriptor.format = format;
    descriptor.usage = usage;
    return device.CreateTexture(&descriptor);
}

} // namespace

struct ViewportRenderer::Pick {
    wgpu::Buffer buffer;
    u32 x = 0;
    u32 y = 0;
    bool requested = false; // waiting for a copy to be recorded
    bool copied = false;    // copy recorded, map after submit
    bool pending = false;   // map in flight
    std::optional<Entity> result;
};

ViewportRenderer::ViewportRenderer(GpuResources& resources, ShaderCompiler& shaders, SceneRenderer& scene,
                                   SceneSync& sync, LightSync& lights, MaterialTable& materials,
                                   wgpu::TextureFormat format)
    : m_resources(resources), m_scene(scene), m_sync(sync), m_lights(lights), m_materials(materials), m_format(format),
      m_pick(std::make_shared<Pick>()) {
    const wgpu::Device& device = m_resources.Device();
    const GpuDrawQueue& queue = m_scene.DrawQueue();

    // Entity-id pass: same bind group convention as the scene passes (groups 1 and 2 empty).
    if (const wgpu::ShaderModule module = shaders.Compile("engine/editor/picking.wgsl")) {
        const wgpu::BindGroupLayout layouts[] = {queue.DrawLayout(), queue.EmptyLayout(), queue.EmptyLayout(),
                                                 queue.BatchLayout()};
        wgpu::PipelineLayoutDescriptor layout;
        layout.bindGroupLayoutCount = 4;
        layout.bindGroupLayouts = layouts;
        const wgpu::VertexAttribute position{.format = wgpu::VertexFormat::Float32x3, .offset = 0, .shaderLocation = 0};
        wgpu::VertexBufferLayout vertexLayout;
        vertexLayout.arrayStride = sizeof(PackedVertex);
        vertexLayout.attributeCount = 1;
        vertexLayout.attributes = &position;
        wgpu::ColorTargetState target;
        target.format = kIdFormat;
        wgpu::FragmentState fragment;
        fragment.module = module;
        fragment.entryPoint = "fs_main";
        fragment.targetCount = 1;
        fragment.targets = &target;
        wgpu::DepthStencilState depth;
        depth.format = kDepthFormat;
        depth.depthWriteEnabled = wgpu::OptionalBool::True;
        depth.depthCompare = wgpu::CompareFunction::Less;
        wgpu::RenderPipelineDescriptor pipeline;
        pipeline.label = "editor entity ids";
        pipeline.layout = device.CreatePipelineLayout(&layout);
        pipeline.vertex.module = module;
        pipeline.vertex.entryPoint = "vs_main";
        pipeline.vertex.bufferCount = 1;
        pipeline.vertex.buffers = &vertexLayout;
        pipeline.fragment = &fragment;
        pipeline.depthStencil = &depth;
        pipeline.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        pipeline.primitive.cullMode = wgpu::CullMode::Back;
        m_pickPipeline = device.CreateRenderPipeline(&pipeline);
    }

    // Overlay: frame uniforms, overlay uniforms, entity ids.
    wgpu::BindGroupLayoutEntry entries[3];
    entries[0].binding = 0;
    entries[0].visibility = wgpu::ShaderStage::Fragment;
    entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    entries[1].binding = 1;
    entries[1].visibility = wgpu::ShaderStage::Fragment;
    entries[1].buffer.type = wgpu::BufferBindingType::Uniform;
    entries[2].binding = 2;
    entries[2].visibility = wgpu::ShaderStage::Fragment;
    entries[2].texture.sampleType = wgpu::TextureSampleType::Uint;
    wgpu::BindGroupLayoutDescriptor overlayLayout;
    overlayLayout.label = "editor overlay";
    overlayLayout.entryCount = 3;
    overlayLayout.entries = entries;
    m_overlayLayout = device.CreateBindGroupLayout(&overlayLayout);
    wgpu::BufferDescriptor uniforms;
    uniforms.label = "editor overlay uniforms";
    uniforms.size = sizeof(OverlayUniforms);
    uniforms.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_overlayUniforms = device.CreateBuffer(&uniforms);

    if (const wgpu::ShaderModule module = shaders.Compile("engine/editor/overlay.wgsl")) {
        wgpu::PipelineLayoutDescriptor layout;
        layout.bindGroupLayoutCount = 1;
        layout.bindGroupLayouts = &m_overlayLayout;
        const wgpu::PipelineLayout pipelineLayout = device.CreatePipelineLayout(&layout);
        wgpu::BlendState blend;
        blend.color = {wgpu::BlendOperation::Add, wgpu::BlendFactor::SrcAlpha, wgpu::BlendFactor::OneMinusSrcAlpha};
        blend.alpha = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrcAlpha};
        wgpu::ColorTargetState target;
        target.format = m_format;
        target.blend = &blend;
        auto build = [&](const char* label, const char* entry, wgpu::CompareFunction compare) {
            wgpu::FragmentState fragment;
            fragment.module = module;
            fragment.entryPoint = entry;
            fragment.targetCount = 1;
            fragment.targets = &target;
            wgpu::DepthStencilState depth;
            depth.format = kDepthFormat;
            depth.depthWriteEnabled = wgpu::OptionalBool::False;
            depth.depthCompare = compare;
            wgpu::RenderPipelineDescriptor pipeline;
            pipeline.label = label;
            pipeline.layout = pipelineLayout;
            pipeline.vertex.module = module;
            pipeline.vertex.entryPoint = "vs_fullscreen";
            pipeline.fragment = &fragment;
            pipeline.depthStencil = &depth;
            return device.CreateRenderPipeline(&pipeline);
        };
        m_gridPipeline = build("editor grid", "fs_grid", wgpu::CompareFunction::Less);
        m_outlinePipeline = build("editor outline", "fs_outline", wgpu::CompareFunction::Always);
    }

    wgpu::BufferDescriptor readback;
    readback.label = "editor pick readback";
    readback.size = 256;
    readback.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
    m_pick->buffer = device.CreateBuffer(&readback);
}

ViewportRenderer::~ViewportRenderer() {
    m_overlayGroup = nullptr;
    m_colorView = nullptr;
    m_idsView = nullptr;
    m_idDepthView = nullptr;
    m_previousView = nullptr;
    m_resources.Retire(std::move(m_color));
    m_resources.Retire(std::move(m_ids));
    m_resources.Retire(std::move(m_idDepth));
    if (m_previousTexture) {
        m_resources.Retire(std::move(m_previousTexture));
    }
    m_resources.Retire(std::move(m_overlayUniforms));
    // The pick buffer may still be mapping: the shared Pick keeps it alive until the callback ran.
}

void ViewportRenderer::SetSize(u32 width, u32 height) {
    m_requestedWidth = std::max(width, 1u);
    m_requestedHeight = std::max(height, 1u);
}

ImTextureID ViewportRenderer::Texture() const {
    if (!m_rendered || !m_colorView) {
        return ImTextureID{};
    }
    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(m_colorView.Get()));
}

void ViewportRenderer::EnsureTargets() {
    if (m_width == m_requestedWidth && m_height == m_requestedHeight && m_color) {
        return;
    }
    const wgpu::Device& device = m_resources.Device();
    // The UI frame being built may still show the old image: keep it until EndFrame.
    m_previousTexture = std::move(m_color);
    m_previousView = std::move(m_colorView);
    if (m_ids) {
        m_resources.Retire(std::move(m_ids));
        m_resources.Retire(std::move(m_idDepth));
    }
    m_width = m_requestedWidth;
    m_height = m_requestedHeight;
    using U = wgpu::TextureUsage;
    m_color = CreateTexture(device, "editor viewport", m_width, m_height, m_format, U::RenderAttachment | U::TextureBinding);
    m_colorView = m_color.CreateView();
    m_ids = CreateTexture(device, "editor entity ids", m_width, m_height, kIdFormat,
                          U::RenderAttachment | U::TextureBinding | U::CopySrc);
    m_idsView = m_ids.CreateView();
    m_idDepth = CreateTexture(device, "editor id depth", m_width, m_height, kDepthFormat, U::RenderAttachment);
    m_idDepthView = m_idDepth.CreateView();
    const wgpu::BindGroupEntry entries[] = {{.binding = 0, .buffer = m_scene.FrameUniformBuffer()},
                                            {.binding = 1, .buffer = m_overlayUniforms},
                                            {.binding = 2, .textureView = m_idsView}};
    wgpu::BindGroupDescriptor group;
    group.label = "editor overlay";
    group.layout = m_overlayLayout;
    group.entryCount = 3;
    group.entries = entries;
    m_overlayGroup = device.CreateBindGroup(&group);
    m_rendered = false;
    m_invalidated = true;
}

bool ViewportRenderer::Render(const wgpu::CommandEncoder& encoder, const EditorContext& context,
                              const ViewportFrame& frame) {
    if (!IsValid()) {
        return false;
    }
    EnsureTargets();
    const EditorCamera& camera = context.Camera();
    const bool dirty = m_invalidated || frame.sceneChanged || frame.lightsChanged ||
                       camera.Revision() != m_cameraRevision || context.GetSelection().Revision() != m_selectionRevision ||
                       context.DebugMode() != m_debugMode || context.ShowGrid() != m_grid ||
                       context.Mode() == EditorMode::Play || context.GameViewActive() != m_gameView;
    bool recorded = false;
    if (dirty) {
        m_invalidated = false;
        m_cameraRevision = camera.Revision();
        m_selectionRevision = context.GetSelection().Revision();
        m_debugMode = context.DebugMode();
        m_grid = context.ShowGrid();
        m_gameView = context.GameViewActive();

        RenderView view;
        view.width = m_width;
        view.height = m_height;
        const f32 aspect = static_cast<f32>(m_width) / static_cast<f32>(m_height);
        if (m_gameView) {
            const ActiveCamera& game = *context.GameCamera();
            const CameraView gameView = MakeCameraView(game.camera, game.world, aspect);
            view.view = gameView.view;
            view.projection = gameView.projection;
        } else {
            view.view = camera.View();
            view.projection = camera.Projection(aspect);
        }
        view.seconds = frame.seconds;
        view.delta = frame.delta;
        view.frameIndex = m_frameIndex++;
        view.ambient = SceneAmbient(context.GetWorld());
        view.exposure = 1.0f;
        view.debugMode = context.DebugMode();
        // --verteron-bg #0b0d12, linear.
        view.clearColor = {SrgbToLinear(0x0b / 255.0f), SrgbToLinear(0x0d / 255.0f), SrgbToLinear(0x12 / 255.0f), 1.0f};
        m_scene.Update(m_sync, m_lights, m_materials, frame.lightsChanged, view);
        if (!m_scene.StatisticsPending()) {
            m_scene.RequestStatistics(); // one small readback in flight at most
        }
        m_scene.Render(encoder, view, m_colorView);

        // Overlay uniforms: colours, flags and the selection.
        OverlayUniforms uniforms{};
        Color(uniforms.outline, 0xf59e0b, 1.0f);  // beam
        Color(uniforms.grid, 0x64708a, 0.55f);    // text-dim
        Color(uniforms.axisX, 0xef4444, 0.85f);   // err: the x axis
        Color(uniforms.axisZ, 0x38bdf8, 0.85f);   // sky: the z axis
        const auto selected = context.GetSelection().Entities();
        const u32 count = static_cast<u32>(std::min<usize>(selected.size(), 32));
        uniforms.flags[0] = count;
        uniforms.flags[1] = context.ShowGrid() ? 1u : 0u;
        for (u32 i = 0; i < count; ++i) {
            uniforms.selected[i * 2] = selected[i].index;
            uniforms.selected[i * 2 + 1] = selected[i].generation;
        }
        m_resources.Queue().WriteBuffer(m_overlayUniforms, 0, &uniforms, sizeof(uniforms));

        RecordIds(encoder);
        RecordOverlay(encoder, context);
        m_rendered = true;
        recorded = true;
    }
    if (m_pick->requested && m_rendered && !m_pick->pending && !m_pick->copied) {
        RecordPickCopy(encoder);
        recorded = true;
    }
    return recorded;
}

void ViewportRenderer::RecordIds(const wgpu::CommandEncoder& encoder) {
    wgpu::RenderPassColorAttachment color;
    color.view = m_idsView;
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {0.0, 0.0, 0.0, 0.0};
    wgpu::RenderPassDepthStencilAttachment depth;
    depth.view = m_idDepthView;
    depth.depthLoadOp = wgpu::LoadOp::Clear;
    depth.depthStoreOp = wgpu::StoreOp::Discard;
    depth.depthClearValue = 1.0f;
    wgpu::RenderPassDescriptor pass;
    pass.label = "editor entity ids";
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    pass.depthStencilAttachment = &depth;
    const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&pass);
    const GpuDrawQueue& queue = m_scene.DrawQueue();
    render.SetPipeline(m_pickPipeline);
    render.SetBindGroup(1, queue.EmptyGroup());
    render.SetBindGroup(2, queue.EmptyGroup());
    queue.Draw(render, m_scene.Meshes(), 0);
    if (queue.OcclusionEnabled()) {
        queue.Draw(render, m_scene.Meshes(), queue.LateView());
    }
    render.End();
}

void ViewportRenderer::RecordOverlay(const wgpu::CommandEncoder& encoder, const EditorContext&) {
    wgpu::RenderPassColorAttachment color;
    color.view = m_colorView;
    color.loadOp = wgpu::LoadOp::Load;
    color.storeOp = wgpu::StoreOp::Store;
    wgpu::RenderPassDepthStencilAttachment depth;
    depth.view = m_scene.DepthView();
    depth.depthLoadOp = wgpu::LoadOp::Load;
    depth.depthStoreOp = wgpu::StoreOp::Store;
    depth.depthClearValue = 1.0f; // unused with Load, but the browser binding rejects the NaN default
    wgpu::RenderPassDescriptor pass;
    pass.label = "editor overlay";
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    pass.depthStencilAttachment = &depth;
    const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&pass);
    render.SetBindGroup(0, m_overlayGroup);
    render.SetPipeline(m_gridPipeline);
    render.Draw(3);
    render.SetPipeline(m_outlinePipeline);
    render.Draw(3);
    render.End();
}

void ViewportRenderer::RequestPick(u32 x, u32 y) {
    m_pick->x = std::min(x, m_width > 0 ? m_width - 1 : 0);
    m_pick->y = std::min(y, m_height > 0 ? m_height - 1 : 0);
    m_pick->requested = true;
    m_pick->result.reset();
}

void ViewportRenderer::RecordPickCopy(const wgpu::CommandEncoder& encoder) {
    wgpu::TexelCopyTextureInfo source;
    source.texture = m_ids;
    source.origin = {m_pick->x, m_pick->y, 0};
    wgpu::TexelCopyBufferInfo destination;
    destination.buffer = m_pick->buffer;
    destination.layout.bytesPerRow = 256;
    destination.layout.rowsPerImage = 1;
    const wgpu::Extent3D size{1, 1, 1};
    encoder.CopyTextureToBuffer(&source, &destination, &size);
    m_pick->requested = false;
    m_pick->copied = true;
}

void ViewportRenderer::AfterSubmit() {
    m_scene.AfterSubmit();
    if (!m_pick->copied) {
        return;
    }
    m_pick->copied = false;
    m_pick->pending = true;
    std::shared_ptr<Pick> pick = m_pick;
    pick->buffer.MapAsync(wgpu::MapMode::Read, 0, 8, wgpu::CallbackMode::AllowSpontaneous,
                          [pick](wgpu::MapAsyncStatus status, wgpu::StringView) {
                              pick->pending = false;
                              if (status != wgpu::MapAsyncStatus::Success) {
                                  pick->result = kNullEntity;
                                  return;
                              }
                              const auto* id = static_cast<const u32*>(pick->buffer.GetConstMappedRange(0, 8));
                              pick->result = id != nullptr && id[1] != 0 ? Entity{id[0], id[1]} : kNullEntity;
                              pick->buffer.Unmap();
                          });
}

std::optional<Entity> ViewportRenderer::TakePickResult() {
    std::optional<Entity> result = m_pick->result;
    m_pick->result.reset();
    return result;
}

bool ViewportRenderer::Busy() const {
    return m_pick->requested || m_pick->copied || m_pick->pending || m_pick->result.has_value() ||
           m_scene.StatisticsPending();
}

std::vector<RenderPassInfo> ViewportRenderer::Passes() const {
    std::vector<RenderPassInfo> passes = m_scene.DescribePasses();
    passes.push_back({"Editor: entity ids", false, "rg32uint, camera-visible instances (picking, outline)", true});
    passes.push_back({"Editor: grid + outline", false, "fullscreen, depth-tested grid, id-buffer edges", true});
    return passes;
}

} // namespace vt::editor
