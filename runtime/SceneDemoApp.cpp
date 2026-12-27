#include "SceneDemoApp.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <variant>

#include <glm/gtc/matrix_transform.hpp>

#include "core/Log.h"
#include "geometry/PrimitiveShapes.h"
#include "render/Conemap.h"
#include "render/FrameUniforms.h"
#include "scene/SceneComponents.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt {

namespace {

constexpr wgpu::TextureFormat kDepthFormat = wgpu::TextureFormat::Depth24Plus;
constexpr f32 kCameraNear = 0.1f;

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

// Material from an sRGB hex color (design tokens are sRGB).
MaterialDesc MakeMaterial(u32 rgb, f32 specular, f32 shininess, f32 emission = 0.0f) {
    const glm::vec3 color(SrgbToLinear(static_cast<f32>((rgb >> 16) & 0xFF) / 255.0f),
                          SrgbToLinear(static_cast<f32>((rgb >> 8) & 0xFF) / 255.0f),
                          SrgbToLinear(static_cast<f32>(rgb & 0xFF) / 255.0f));
    MaterialDesc desc;
    desc.diffuse = color;
    desc.specular = glm::vec3(specular);
    desc.shininess = shininess;
    desc.emission = color * emission;
    return desc;
}

// Brick wall heights: bevelled bricks in staggered rows with mortar grooves and a little surface noise.
std::vector<f32> BrickHeights(u32 size) {
    std::vector<f32> heights(static_cast<usize>(size) * size);
    const f32 rows = 4.0f;
    const f32 columns = 2.0f;
    for (u32 y = 0; y < size; ++y) {
        for (u32 x = 0; x < size; ++x) {
            const f32 v = (static_cast<f32>(y) + 0.5f) / static_cast<f32>(size) * rows;
            const f32 row = std::floor(v);
            const f32 u = (static_cast<f32>(x) + 0.5f) / static_cast<f32>(size) * columns +
                          (static_cast<i32>(row) % 2 == 0 ? 0.0f : 0.5f);
            const f32 fu = u - std::floor(u);
            const f32 fv = v - row;
            const f32 edge = std::min(std::min(fu, 1.0f - fu) * 2.0f, std::min(fv, 1.0f - fv)); // to the mortar
            const f32 bevel = std::clamp((edge - 0.03f) / 0.08f, 0.0f, 1.0f);
            // Gentle, low-frequency unevenness of the brick faces (periods of 1/2 and 1/3 tile).
            const f32 tau = 6.2831853f;
            const f32 noise = 0.04f * std::sin((static_cast<f32>(x) / static_cast<f32>(size) * 2.0f + row * 0.37f) * tau) *
                              std::sin((static_cast<f32>(y) / static_cast<f32>(size) * 3.0f) * tau);
            heights[static_cast<usize>(y) * size + x] = std::clamp(0.1f + 0.8f * bevel + noise * bevel, 0.0f, 1.0f);
        }
    }
    return heights;
}

} // namespace

u32 SceneDemoApp::CreateBrickRelief() {
    const u32 size = m_conemaps->LayerSize();
    std::vector<f32> heights = BrickHeights(size);
    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    const u32 layer = m_conemaps->Add(encoder, heights);
    // Verify the WGSL generator against the CPU reference on this very map.
    m_conemaps->Readback(encoder, layer, [heights, size](std::vector<f32> gpu) {
        const std::vector<f32> reference = GenerateConemap(heights, size, size);
        f32 maxHeightError = 0.0f;
        f32 maxTangentError = 0.0f;
        u32 unsafe = 0;
        for (usize i = 0; i < reference.size(); ++i) {
            maxHeightError = std::max(maxHeightError, std::abs(gpu[i * 2] - heights[i]));
            const f32 tangent = gpu[i * 2 + 1];
            maxTangentError = std::max(maxTangentError, std::abs(tangent - reference[i]) / std::max(reference[i], 1e-3f));
            unsafe += tangent > reference[i] ? 1u : 0u; // a wider cone than the reference would be unsafe
        }
        if (unsafe == 0 && maxHeightError < 2e-3f && maxTangentError < 4e-3f) {
            VT_LOG_INFO("conemap: GPU matches CPU reference ({}x{}, max height error {}, max tangent error {})",
                        size, size, maxHeightError, maxTangentError);
        } else {
            VT_LOG_ERROR("conemap: GPU differs from CPU reference ({} unsafe texels, max height error {}, max "
                         "tangent error {})",
                         unsafe, maxHeightError, maxTangentError);
        }
    });
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1);
    m_conemaps->BeginReadbacks();
    return layer;
}

bool SceneDemoApp::Init(u32 width, u32 height) {
    m_world = std::make_unique<World>(m_registry);
    m_sync = std::make_unique<SceneSync>(*m_world);
    m_lightSync = std::make_unique<LightSync>(*m_world);
    m_gpu.Initialize("#canvas", width, height);
    return m_gpu.State() != GpuState::Failed;
}

void SceneDemoApp::BuildScene(u32 sphere, u32 box, u32 brickRelief) {
    World& world = *m_world;
    const u32 sunMaterial = m_materials.Add(MakeMaterial(0xf59e0b, 0.0f, 1.0f, 1.0f)); // beam, emissive
    const u32 planetMaterials[5] = {
        m_materials.Add(MakeMaterial(0x7c6cf0, 0.5f, 48.0f)), // particle
        m_materials.Add(MakeMaterial(0x38bdf8, 0.6f, 64.0f)), // sky
        m_materials.Add(MakeMaterial(0x4ade80, 0.3f, 24.0f)),
        m_materials.Add(MakeMaterial(0xf472b6, 0.4f, 32.0f)),
        m_materials.Add(MakeMaterial(0xe2e8f0, 0.2f, 16.0f)),
    };
    const u32 moonMaterial = m_materials.Add(MakeMaterial(0x8b95a7, 0.1f, 8.0f));
    MaterialDesc brick = MakeMaterial(0x8a5a44, 0.25f, 24.0f); // brick
    brick.reliefScale = 0.06f;
    brick.uvScale = 7.0f;
    const u32 groundMaterial = m_materials.Add(brick);
    m_materials.SetReliefLayer(groundMaterial, brickRelief);

    auto node = [&](glm::vec3 position, f32 scale, Entity parent) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{position, glm::quat(1, 0, 0, 0), glm::vec3(scale)});
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        return e;
    };
    auto renderable = [&](Entity e, u32 mesh, u32 material) {
        world.Add(e, MeshRenderer{mesh, material});
        return e;
    };

    const Entity sun = renderable(node({0, 0, 0}, 1.6f, kNullEntity), sphere, sunMaterial);
    world.Add(sun, Light{static_cast<u32>(LightType::Point), {1.0f, 0.86f, 0.62f}, 32.0f, 40.0f, 0.0f, 0.0f});
    m_spinners.push_back({sun, {0, 1, 0}, 0.3f});
    // Key light from above with cascaded shadows onto the ground plane.
    const Entity key = node({0, 0, 0}, 1.0f, kNullEntity);
    world.Get<LocalTransform>(key)->rotation =
        glm::quatLookAt(glm::normalize(glm::vec3(0.35f, -1.0f, -0.3f)), glm::vec3(0, 0, -1));
    Light keyLight{static_cast<u32>(LightType::Directional), {0.85f, 0.9f, 1.0f}, 0.9f, 0.0f, 0.0f, 0.0f};
    keyLight.castShadows = true;
    world.Add(key, keyLight);
    // Spot light (sky blue) with a shadow tile.
    const Entity spot = node({-6.0f, 5.0f, 3.0f}, 1.0f, kNullEntity);
    world.Get<LocalTransform>(spot)->rotation =
        glm::quatLookAt(glm::normalize(glm::vec3(-3.0f, -3.2f, 0.0f) - glm::vec3(-6.0f, 5.0f, 3.0f)),
                        glm::vec3(0, 1, 0));
    Light spotLight{static_cast<u32>(LightType::Spot), {0.22f, 0.74f, 0.97f}, 40.0f, 30.0f, 22.0f, 32.0f};
    spotLight.castShadows = true;
    world.Add(spot, spotLight);
    // Ground plane that receives the shadows.
    const Entity ground = renderable(node({0, -3.4f, -1.0f}, 1.0f, kNullEntity), box, groundMaterial);
    world.Get<LocalTransform>(ground)->scale = glm::vec3(34.0f, 0.2f, 26.0f);
    // Behind the camera: the culling pass must drop it (checked through the visible-count readback).
    renderable(node({0, 9.0f, 30.0f}, 1.0f, kNullEntity), sphere, planetMaterials[1]);

    for (int i = 0; i < 7; ++i) {
        // A pivot at the sun's position rotates; the planet sits at a distance on it.
        const Entity pivot = node({0, 0, 0}, 1.0f, kNullEntity);
        m_spinners.push_back({pivot, glm::normalize(glm::vec3(0.08f * static_cast<f32>(i % 3), 1, 0)),
                              0.9f / (1.0f + 0.45f * static_cast<f32>(i))});
        const f32 distance = 2.4f + 1.15f * static_cast<f32>(i);
        const Entity planet =
            renderable(node({distance, 0, 0}, 0.45f + 0.07f * static_cast<f32>(i % 3), pivot), sphere,
                       planetMaterials[i % 5]);
        m_spinners.push_back({planet, {0.3f, 1, 0.2f}, 1.5f});
        for (int m = 0; m < i % 3 + 1; ++m) {
            const f32 angle = 6.2831853f * static_cast<f32>(m) / static_cast<f32>(i % 3 + 1);
            const Entity moonPivot = node({0, 0, 0}, 1.0f, planet);
            m_spinners.push_back({moonPivot, {0, 1, 0}, 2.0f + 0.5f * static_cast<f32>(m)});
            renderable(node({1.4f * std::cos(angle), 0.2f, 1.4f * std::sin(angle)}, 0.35f, moonPivot), box,
                       moonMaterial);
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
    m_meshes = std::make_unique<GpuMeshPool>(*m_resources);
    m_drawQueue = std::make_unique<GpuDrawQueue>(*m_resources, *m_shaders);
    m_shadows = std::make_unique<ShadowRenderer>(*m_resources, *m_shaders, *m_drawQueue, m_shadowPlanner.Settings());
    m_conemaps = std::make_unique<ConemapLibrary>(*m_resources, *m_shaders, 256);
    m_forward = std::make_unique<ForwardRenderer>(*m_resources, *m_shaders, *m_drawQueue, *m_shadows, *m_conemaps,
                                                  m_shadingModel, m_gpu.SurfaceFormat(), kDepthFormat);
    if (!m_scene->IsValid() || !m_drawQueue->IsValid() || !m_shadows->IsValid() || !m_conemaps->IsValid() ||
        !m_forward->IsValid()) {
        return false;
    }
    const MeshUploadResult sphere = m_meshes->AddMesh(CreateUvSphere(0.5f, 40, 20));
    const MeshUploadResult box = m_meshes->AddMesh(CreateBox());
    if (!sphere.ok || !box.ok) {
        VT_LOG_ERROR("demo meshes: {}{}", sphere.error, box.error);
        return false;
    }
    BuildScene(sphere.primitives[0], box.primitives[0], CreateBrickRelief());

    wgpu::BufferDescriptor uniforms;
    uniforms.label = "frame uniforms";
    uniforms.size = sizeof(FrameUniforms);
    uniforms.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    m_frameUniforms = device.CreateBuffer(&uniforms);
    return true;
}

void SceneDemoApp::EnsureDepthTarget() {
    if (m_depth && m_depthWidth == m_gpu.Width() && m_depthHeight == m_gpu.Height()) {
        return;
    }
    m_resources->Retire(std::move(m_depth));
    wgpu::TextureDescriptor descriptor;
    descriptor.label = "depth";
    descriptor.size = {m_gpu.Width(), m_gpu.Height(), 1};
    descriptor.format = kDepthFormat;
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
    if (!m_gpu.FirstError().empty()) {
        if (!m_failureReported) {
            m_failureReported = true;
            ShowPageError("WebGPU error: " + m_gpu.FirstError());
        }
        return true; // stop rendering, keep the message visible
    }
    if (!m_resources && !CreateRenderer()) {
        ShowPageError("Failed to create the renderer (see the browser console for shader errors).");
        return false;
    }

    // Game logic, then the change upload. The demo animates with a fixed step per frame (not wall-clock
    // time) so that a given frame always looks the same: screenshots and the CI check are reproducible.
    Animate(static_cast<f32>(m_frameIndex) / 60.0f);
    const SceneSyncStats stats = m_sync->Sync();
    const bool lightsChanged = m_lightSync->Sync(*m_sync);
    if (lightsChanged) {
        m_shadowPlanner.Plan(m_lightSync->MutableLights(), kCameraNear);
        m_shadows->SetPlan(m_shadowPlanner.Views(), m_lightSync->Lights());
    }
    m_scene->Upload(*m_sync);
    m_meshes->Flush();
    m_drawQueue->Update(*m_sync, *m_scene, *m_meshes, m_frameUniforms, m_shadows->Views(), m_shadows->ViewCount());
    m_shadows->Update(*m_scene, m_frameUniforms);
    m_forward->Update(m_lightSync->Lights(), lightsChanged, m_materials);
    if (!m_loggedScene) {
        m_loggedScene = true;
        VT_LOG_INFO("scene: {} nodes, {} levels, {} renderables, {} draw batches, {} lights, {} shadow views, "
                    "shading: {}",
                    stats.nodes, stats.levels, m_scene->RenderableCount(), m_drawQueue->BatchCount(),
                    m_lightSync->Lights().size(), m_shadows->ViewCount(), m_forward->ShadingModel().Name());
    }

    const wgpu::Texture target = m_gpu.AcquireSurfaceTexture();
    if (!target) {
        return true;
    }
    EnsureDepthTarget();

    const f32 aspect = static_cast<f32>(m_gpu.Width()) / static_cast<f32>(m_gpu.Height());
    const glm::mat4 view = glm::lookAt(glm::vec3(0, 9.0f, 14.0f), glm::vec3(0, 0, -1.5f), glm::vec3(0, 1, 0));
    const glm::mat4 projection = glm::perspective(glm::radians(50.0f), aspect, kCameraNear, 200.0f);
    const f32 delta = static_cast<f32>(frame.timeSeconds - m_lastTime);
    m_lastTime = frame.timeSeconds;
    const FrameUniforms uniforms = FrameUniforms::Make(
        view, projection, {static_cast<f32>(m_gpu.Width()), static_cast<f32>(m_gpu.Height())},
        static_cast<f32>(frame.timeSeconds), delta, static_cast<f32>(m_frameIndex++), glm::vec3(0.02f));
    m_gpu.Queue().WriteBuffer(m_frameUniforms, 0, &uniforms, sizeof(uniforms));

    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    {
        const wgpu::ComputePassEncoder compute = encoder.BeginComputePass();
        m_scene->Propagate(compute);
        m_shadows->Setup(compute);
        m_drawQueue->Cull(compute);
        compute.End();
    }
    m_shadows->Render(encoder, *m_drawQueue, *m_meshes);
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
        m_forward->Render(render, *m_drawQueue, *m_meshes);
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
    if (m_resources) {
        m_resources->Retire(std::move(m_depth));
        m_resources->Retire(std::move(m_frameUniforms));
    }
    m_forward.reset();
    m_conemaps.reset();
    m_shadows.reset();
    m_drawQueue.reset();
    m_meshes.reset();
    m_scene.reset();
    m_shaders.reset();
    m_resources.reset(); // destroys everything retired
    m_lightSync.reset();
    m_sync.reset();
    m_world.reset();
    m_gpu.Shutdown();
}

} // namespace vt
