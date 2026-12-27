#include "SceneDemoApp.h"

#include <cmath>
#include <type_traits>
#include <variant>

#include <glm/gtc/matrix_transform.hpp>

#include "core/Log.h"
#include "geometry/PrimitiveShapes.h"
#include "render/FrameUniforms.h"
#include "scene/SceneComponents.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt {

namespace {

#if VT_PLATFORM_WEB
// Shows a message in the page (the HTML shell provides window.verteronShowError).
EM_JS(void, vt_show_page_error, (const char* message), {
    if (window.verteronShowError) {
        window.verteronShowError(UTF8ToString(message));
    }
});
void ShowPageError(const std::string& message) {
    vt_show_page_error(message.c_str());
}
#else
void ShowPageError(const std::string&) {}
#endif

} // namespace

bool SceneDemoApp::Init(u32 width, u32 height) {
    m_world = std::make_unique<World>(m_registry);
    m_sync = std::make_unique<SceneSync>(*m_world);
    m_gpu.Initialize("#canvas", width, height);
    return m_gpu.State() != GpuState::Failed;
}

void SceneDemoApp::BuildScene(u32 sphere, u32 box) {
    World& world = *m_world;
    auto node = [&](glm::vec3 position, f32 scale, Entity parent, i32 material, u32 mesh) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{position, glm::quat(1, 0, 0, 0), glm::vec3(scale)});
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        if (material >= 0) {
            world.Add(e, MeshRenderer{mesh, static_cast<u32>(material)});
        }
        return e;
    };

    const Entity sun = node({0, 0, 0}, 1.6f, kNullEntity, 0, sphere);
    // Behind the camera: the culling pass must drop it (checked through the visible-count readback).
    node({0, 9.0f, 30.0f}, 1.0f, kNullEntity, 2, sphere);
    m_spinners.push_back({sun, {0, 1, 0}, 0.3f});
    for (int i = 0; i < 7; ++i) {
        // A pivot at the sun's position rotates; the planet sits at a distance on it.
        const Entity pivot = node({0, 0, 0}, 1.0f, kNullEntity, -1, 0);
        m_spinners.push_back({pivot, glm::normalize(glm::vec3(0.08f * static_cast<f32>(i % 3), 1, 0)),
                              0.9f / (1.0f + 0.45f * static_cast<f32>(i))});
        const f32 distance = 2.4f + 1.15f * static_cast<f32>(i);
        const Entity planet = node({distance, 0, 0}, 0.45f + 0.07f * static_cast<f32>(i % 3), pivot, 1 + i % 5, sphere);
        m_spinners.push_back({planet, {0.3f, 1, 0.2f}, 1.5f});
        for (int m = 0; m < i % 3 + 1; ++m) {
            const f32 angle = 6.2831853f * static_cast<f32>(m) / static_cast<f32>(i % 3 + 1);
            const Entity moonPivot = node({0, 0, 0}, 1.0f, planet, -1, 0);
            m_spinners.push_back({moonPivot, {0, 1, 0}, 2.0f + 0.5f * static_cast<f32>(m)});
            node({1.4f * std::cos(angle), 0.2f, 1.4f * std::sin(angle)}, 0.35f, moonPivot, 5, box);
        }
    }
}

void SceneDemoApp::Animate(f32 time) {
    for (const Spinner& spinner : m_spinners) {
        m_world->Get<LocalTransform>(spinner.entity)->rotation = glm::angleAxis(time * spinner.speed, spinner.axis);
    }
}

bool SceneDemoApp::CreateRenderer() {
    const wgpu::Device& device = m_gpu.Device();
    m_resources = std::make_unique<GpuResources>(device, m_gpu.Queue());
    m_shaders = std::make_unique<ShaderCompiler>(device, m_shaderSource);
    m_scene = std::make_unique<GpuScene>(*m_resources, *m_shaders);
    if (!m_scene->IsValid()) {
        return false;
    }

    m_meshes = std::make_unique<GpuMeshPool>(*m_resources);
    m_drawQueue = std::make_unique<GpuDrawQueue>(*m_resources, *m_shaders);
    if (!m_drawQueue->IsValid()) {
        return false;
    }
    const MeshUploadResult sphere = m_meshes->AddMesh(CreateUvSphere(0.5f, 40, 20));
    const MeshUploadResult box = m_meshes->AddMesh(CreateBox());
    if (!sphere.ok || !box.ok) {
        VT_LOG_ERROR("demo meshes: {}{}", sphere.error, box.error);
        return false;
    }
    BuildScene(sphere.primitives[0], box.primitives[0]);

    const wgpu::ShaderModule module = m_shaders->Compile("engine/debug/mesh_preview.wgsl");
    if (!module) {
        return false;
    }
    wgpu::BufferDescriptor uniforms;
    uniforms.label = "frame uniforms";
    uniforms.size = sizeof(FrameUniforms);
    uniforms.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_frameUniforms = device.CreateBuffer(&uniforms);

    const wgpu::BindGroupLayout layouts[] = {m_drawQueue->DrawLayout(), m_drawQueue->EmptyLayout(),
                                             m_drawQueue->EmptyLayout(), m_drawQueue->BatchLayout()};
    wgpu::PipelineLayoutDescriptor layoutDescriptor;
    layoutDescriptor.bindGroupLayoutCount = 4;
    layoutDescriptor.bindGroupLayouts = layouts;
    const wgpu::PipelineLayout pipelineLayout = device.CreatePipelineLayout(&layoutDescriptor);

    const wgpu::VertexAttribute attributes[] = {
        {.format = wgpu::VertexFormat::Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = wgpu::VertexFormat::Float32x3, .offset = 12, .shaderLocation = 1},
        {.format = wgpu::VertexFormat::Float32x2, .offset = 24, .shaderLocation = 2},
    };
    wgpu::VertexBufferLayout vertexLayout;
    vertexLayout.arrayStride = sizeof(PackedVertex);
    vertexLayout.attributeCount = 3;
    vertexLayout.attributes = attributes;

    wgpu::ColorTargetState colorTarget;
    colorTarget.format = m_gpu.SurfaceFormat();
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fs_main";
    fragment.targetCount = 1;
    fragment.targets = &colorTarget;
    wgpu::DepthStencilState depth;
    depth.format = wgpu::TextureFormat::Depth24Plus;
    depth.depthWriteEnabled = wgpu::OptionalBool::True;
    depth.depthCompare = wgpu::CompareFunction::Less;

    wgpu::RenderPipelineDescriptor pipeline;
    pipeline.label = "mesh preview";
    pipeline.layout = pipelineLayout;
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = "vs_main";
    pipeline.vertex.bufferCount = 1;
    pipeline.vertex.buffers = &vertexLayout;
    pipeline.fragment = &fragment;
    pipeline.depthStencil = &depth;
    pipeline.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    pipeline.primitive.cullMode = wgpu::CullMode::Back;
    m_drawPipeline = device.CreateRenderPipeline(&pipeline);
    return static_cast<bool>(m_drawPipeline);
}

void SceneDemoApp::EnsureDepthTarget() {
    if (m_depth && m_depthWidth == m_gpu.Width() && m_depthHeight == m_gpu.Height()) {
        return;
    }
    m_resources->Retire(std::move(m_depth));
    wgpu::TextureDescriptor descriptor;
    descriptor.label = "depth";
    descriptor.size = {m_gpu.Width(), m_gpu.Height(), 1};
    descriptor.format = wgpu::TextureFormat::Depth24Plus;
    descriptor.usage = wgpu::TextureUsage::RenderAttachment;
    m_depth = m_gpu.Device().CreateTexture(&descriptor);
    m_depthWidth = m_gpu.Width();
    m_depthHeight = m_gpu.Height();
}

bool SceneDemoApp::Frame(const FrameInfo& frame) {
    switch (m_gpu.State()) {
    case GpuState::Ready:
        break;
    case GpuState::Failed:
    case GpuState::Lost:
        if (!m_failureReported) {
            m_failureReported = true;
            ShowPageError(m_gpu.State() == GpuState::Lost ? "The GPU device was lost." : m_gpu.FailureReason());
        }
        return true; // keep the page alive so the message stays visible
    default:
        return true; // still initializing
    }
    if (!m_resources && !CreateRenderer()) {
        ShowPageError("Failed to create the renderer (see the browser console for shader errors).");
        return false;
    }

    // Game logic, then the change upload.
    Animate(static_cast<f32>(frame.timeSeconds));
    const SceneSyncStats stats = m_sync->Sync();
    m_scene->Upload(*m_sync);
    m_meshes->Flush();
    m_drawQueue->Update(*m_sync, *m_scene, *m_meshes, m_frameUniforms);
    if (!m_loggedScene) {
        m_loggedScene = true;
        VT_LOG_INFO("scene: {} nodes, {} levels, {} renderables, {} draw batches", stats.nodes, stats.levels,
                    m_scene->RenderableCount(), m_drawQueue->BatchCount());
    }

    const wgpu::Texture target = m_gpu.AcquireSurfaceTexture();
    if (!target) {
        return true;
    }
    EnsureDepthTarget();

    const f32 aspect = static_cast<f32>(m_gpu.Width()) / static_cast<f32>(m_gpu.Height());
    const glm::mat4 view = glm::lookAt(glm::vec3(0, 9.0f, 14.0f), glm::vec3(0, 0, -1.5f), glm::vec3(0, 1, 0));
    const glm::mat4 projection = glm::perspective(glm::radians(50.0f), aspect, 0.1f, 200.0f);
    const f32 delta = static_cast<f32>(frame.timeSeconds - m_lastTime);
    m_lastTime = frame.timeSeconds;
    const FrameUniforms uniforms = FrameUniforms::Make(
        view, projection, {static_cast<f32>(m_gpu.Width()), static_cast<f32>(m_gpu.Height())},
        static_cast<f32>(frame.timeSeconds), delta, static_cast<f32>(m_frameIndex++));
    m_gpu.Queue().WriteBuffer(m_frameUniforms, 0, &uniforms, sizeof(uniforms));

    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    {
        const wgpu::ComputePassEncoder compute = encoder.BeginComputePass();
        m_scene->Propagate(compute);
        m_drawQueue->Cull(compute);
        compute.End();
    }
    if (m_frameIndex == 30) {
        m_drawQueue->RequestVisibleCount(encoder);
    }
    wgpu::RenderPassColorAttachment color;
    color.view = target.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {0.043, 0.051, 0.071, 1.0}; // --vt-bg #0b0d12
    wgpu::RenderPassDepthStencilAttachment depth;
    depth.view = m_depth.CreateView();
    depth.depthLoadOp = wgpu::LoadOp::Clear;
    depth.depthStoreOp = wgpu::StoreOp::Discard;
    depth.depthClearValue = 1.0f;
    wgpu::RenderPassDescriptor pass;
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    pass.depthStencilAttachment = &depth;
    {
        const wgpu::RenderPassEncoder render = encoder.BeginRenderPass(&pass);
        render.SetPipeline(m_drawPipeline);
        m_drawQueue->Draw(render, *m_meshes);
        render.End();
    }
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1);
    m_drawQueue->BeginReadback();
    if (!m_loggedVisible && m_drawQueue->LastVisibleCount()) {
        m_loggedVisible = true;
        VT_LOG_INFO("culling: {} of {} renderables visible", *m_drawQueue->LastVisibleCount(),
                    m_scene->RenderableCount());
    }
    m_gpu.Present();
    m_resources->CollectGarbage();
    return true;
}

void SceneDemoApp::OnEvent(const Event& event) {
    std::visit(
        [this](const auto& e) {
            if constexpr (std::is_same_v<std::decay_t<decltype(e)>, ResizeEvent>) {
                m_gpu.Resize(e.width, e.height);
            }
        },
        event);
}

void SceneDemoApp::Shutdown() {
    m_drawPipeline = nullptr;
    if (m_resources) {
        m_resources->Retire(std::move(m_depth));
        m_resources->Retire(std::move(m_frameUniforms));
    }
    m_drawQueue.reset();
    m_meshes.reset();
    m_scene.reset();
    m_shaders.reset();
    m_resources.reset(); // destroys everything retired
    m_sync.reset();
    m_world.reset();
    m_gpu.Shutdown();
}

} // namespace vt
