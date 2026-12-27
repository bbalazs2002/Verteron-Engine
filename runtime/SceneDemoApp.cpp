#include "SceneDemoApp.h"

#include <cmath>
#include <type_traits>
#include <variant>

#include <glm/gtc/matrix_transform.hpp>

#include "core/Log.h"
#include "scene/SceneComponents.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt {

namespace {

struct FrameUniforms {
    glm::mat4 viewProjection;
    glm::vec4 lightDirection;
};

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
    BuildScene();
    m_gpu.Initialize("#canvas", width, height);
    return m_gpu.State() != GpuState::Failed;
}

void SceneDemoApp::BuildScene() {
    World& world = *m_world;
    auto node = [&](glm::vec3 position, f32 scale, Entity parent, i32 material) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{position, glm::quat(1, 0, 0, 0), glm::vec3(scale)});
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        if (material >= 0) {
            world.Add(e, MeshRenderer{0, static_cast<u32>(material)});
        }
        return e;
    };

    const Entity sun = node({0, 0, 0}, 1.6f, kNullEntity, 0);
    m_spinners.push_back({sun, {0, 1, 0}, 0.3f});
    for (int i = 0; i < 7; ++i) {
        // A pivot at the sun's position rotates; the planet sits at a distance on it.
        const Entity pivot = node({0, 0, 0}, 1.0f, kNullEntity, -1);
        m_spinners.push_back({pivot, glm::normalize(glm::vec3(0.08f * static_cast<f32>(i % 3), 1, 0)),
                              0.9f / (1.0f + 0.45f * static_cast<f32>(i))});
        const f32 distance = 2.4f + 1.15f * static_cast<f32>(i);
        const Entity planet = node({distance, 0, 0}, 0.45f + 0.07f * static_cast<f32>(i % 3), pivot, 1 + i % 5);
        m_spinners.push_back({planet, {0.3f, 1, 0.2f}, 1.5f});
        for (int m = 0; m < i % 3 + 1; ++m) {
            const f32 angle = 6.2831853f * static_cast<f32>(m) / static_cast<f32>(i % 3 + 1);
            const Entity moonPivot = node({0, 0, 0}, 1.0f, planet, -1);
            m_spinners.push_back({moonPivot, {0, 1, 0}, 2.0f + 0.5f * static_cast<f32>(m)});
            node({1.4f * std::cos(angle), 0.2f, 1.4f * std::sin(angle)}, 0.35f, moonPivot, 5);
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

    const wgpu::ShaderModule module = m_shaders->Compile("engine/debug/cube_preview.wgsl");
    if (!module) {
        return false;
    }
    wgpu::BufferDescriptor uniforms;
    uniforms.label = "frame uniforms";
    uniforms.size = sizeof(FrameUniforms);
    uniforms.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_frameUniforms = device.CreateBuffer(&uniforms);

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
    pipeline.label = "cube preview";
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = "vs_main";
    pipeline.fragment = &fragment;
    pipeline.depthStencil = &depth;
    pipeline.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    pipeline.primitive.cullMode = wgpu::CullMode::None;
    m_drawPipeline = device.CreateRenderPipeline(&pipeline);
    return static_cast<bool>(m_drawPipeline);
}

void SceneDemoApp::RebuildDrawBindings() {
    const wgpu::BindGroupEntry entries[] = {
        {.binding = 0, .buffer = m_frameUniforms},
        {.binding = 1, .buffer = m_scene->WorldMatrices()},
        {.binding = 2, .buffer = m_scene->NodeRenders()},
        {.binding = 3, .buffer = m_scene->RenderableSlots()},
    };
    wgpu::BindGroupDescriptor group;
    group.label = "cube preview";
    group.layout = m_drawPipeline.GetBindGroupLayout(0);
    group.entryCount = 4;
    group.entries = entries;
    m_drawGroup = m_gpu.Device().CreateBindGroup(&group);
    m_drawGroupGeneration = m_scene->Generation();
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
    if (!m_loggedScene) {
        m_loggedScene = true;
        VT_LOG_INFO("scene: {} nodes, {} levels, {} renderables", stats.nodes, stats.levels,
                    m_scene->RenderableCount());
    }
    if (m_drawGroupGeneration != m_scene->Generation()) {
        RebuildDrawBindings();
    }

    const wgpu::Texture target = m_gpu.AcquireSurfaceTexture();
    if (!target) {
        return true;
    }
    EnsureDepthTarget();

    const f32 aspect = static_cast<f32>(m_gpu.Width()) / static_cast<f32>(m_gpu.Height());
    const glm::mat4 view = glm::lookAt(glm::vec3(0, 9.0f, 14.0f), glm::vec3(0, 0, -1.5f), glm::vec3(0, 1, 0));
    const glm::mat4 projection = glm::perspective(glm::radians(50.0f), aspect, 0.1f, 200.0f);
    const FrameUniforms uniforms{projection * view, glm::vec4(glm::normalize(glm::vec3(0.4f, 1.0f, 0.6f)), 0)};
    m_gpu.Queue().WriteBuffer(m_frameUniforms, 0, &uniforms, sizeof(uniforms));

    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    {
        const wgpu::ComputePassEncoder compute = encoder.BeginComputePass();
        m_scene->Propagate(compute);
        compute.End();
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
        if (m_scene->RenderableCount() > 0) {
            render.SetPipeline(m_drawPipeline);
            render.SetBindGroup(0, m_drawGroup);
            render.Draw(36, m_scene->RenderableCount());
        }
        render.End();
    }
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1);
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
    m_drawGroup = nullptr;
    m_drawPipeline = nullptr;
    if (m_resources) {
        m_resources->Retire(std::move(m_depth));
        m_resources->Retire(std::move(m_frameUniforms));
    }
    m_scene.reset();
    m_shaders.reset();
    m_resources.reset(); // destroys everything retired
    m_sync.reset();
    m_world.reset();
    m_gpu.Shutdown();
}

} // namespace vt
