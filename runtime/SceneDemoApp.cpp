#include "SceneDemoApp.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <variant>

#include <glm/gtc/matrix_transform.hpp>

#include "core/Log.h"
#include "asset/FileReader.h"
#include "asset/ObjImporter.h"
#include "geometry/PrimitiveShapes.h"
#include "render/Conemap.h"
#include "scene/SceneComponents.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt {

namespace {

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
// Debug view from the page URL (?debug=relief-steps | relief-height | relief-cone | light-count).
EM_JS(int, vt_debug_view_param, (), {
    const names = ['none', 'relief-steps', 'relief-height', 'relief-cone', 'light-count'];
    const index = names.indexOf(new URLSearchParams(window.location.search).get('debug') || 'none');
    return index < 0 ? 0 : index;
});
RenderDebugMode DebugViewFromPage() {
    return static_cast<RenderDebugMode>(vt_debug_view_param());
}
#else
void ShowPageError(const std::string&) {}
RenderDebugMode DebugViewFromPage() {
    return RenderDebugMode::None;
}
#endif

const char* DebugViewName(RenderDebugMode mode) {
    switch (mode) {
    case RenderDebugMode::ReliefSteps:
        return "relief-steps";
    case RenderDebugMode::ReliefHeight:
        return "relief-height";
    case RenderDebugMode::ReliefCone:
        return "relief-cone";
    case RenderDebugMode::LightCount:
        return "light-count";
    case RenderDebugMode::None:
        break;
    }
    return "none";
}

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
    const u32 size = m_renderer->Conemaps().LayerSize();
    std::vector<f32> heights = BrickHeights(size);
    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    const ConemapOptions options{.conservative = true, .wrap = true}; // the brick pattern tiles
    const u32 layer = m_renderer->Conemaps().Add(encoder, heights, options);
    // Verify the WGSL generator against the CPU reference on this very map.
    m_renderer->Conemaps().Readback(encoder, layer, [heights, size, options](std::vector<f32> gpu) {
        const std::vector<f32> reference = GenerateConemap(heights, size, size, options);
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
    m_renderer->Conemaps().BeginReadbacks();
    return layer;
}

bool SceneDemoApp::Init(u32 width, u32 height) {
    m_world = std::make_unique<World>(m_registry);
    m_sync = std::make_unique<SceneSync>(*m_world);
    m_lightSync = std::make_unique<LightSync>(*m_world);
    m_debugMode = DebugViewFromPage();
    if (m_debugMode != RenderDebugMode::None) {
        VT_LOG_INFO("debug view: {}", DebugViewName(m_debugMode));
    }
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
    // The same height map with linear search instead of cone stepping (Architecture 7.6 relief modes).
    MaterialDesc pedestal = MakeMaterial(0x9aa6bd, 0.3f, 32.0f); // text-muted token
    pedestal.reliefMode = ReliefMode::LinearSearch;
    pedestal.reliefScale = 0.08f;
    pedestal.uvScale = 1.0f;
    const u32 pedestalMaterial = m_materials.Add(pedestal);
    m_materials.SetReliefLayer(pedestalMaterial, brickRelief, 32);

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

    // The sun: an emissive sphere with a point light (cube shadows) inside; the sphere itself casts no shadow,
    // otherwise it would block its own light.
    // It hovers above the orbital plane so that the planets' shadows fall onto the ground.
    const Entity sun = renderable(node({0, 4.0f, 0}, 1.6f, kNullEntity), sphere, sunMaterial);
    world.Get<MeshRenderer>(sun)->castShadows = false;
    Light sunLight{static_cast<u32>(LightType::Point), {1.0f, 0.86f, 0.62f}, 100.0f, 40.0f, 0.0f, 0.0f};
    sunLight.castShadows = true;
    world.Add(sun, sunLight);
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
    // A pedestal with linear-search relief.
    const Entity plinth = renderable(node({-6.0f, -1.3f, 3.0f}, 1.0f, kNullEntity), box, pedestalMaterial);
    world.Get<LocalTransform>(plinth)->scale = glm::vec3(4.0f, 4.0f, 3.0f);
    // Hidden behind the pedestal as seen from the camera: occlusion culling must drop it (CI checks the
    // visible count).
    renderable(node({-6.3f, -2.9f, 0.8f}, 0.6f, kNullEntity), sphere, planetMaterials[3]);
    // Small point lights around the ground: each touches only a few clusters (forward+).
    const glm::vec3 accents[] = {{0.49f, 0.42f, 0.94f}, {0.22f, 0.74f, 0.97f}, {0.29f, 0.87f, 0.5f},
                                 {0.96f, 0.45f, 0.71f}};
    for (int i = 0; i < 8; ++i) {
        const f32 angle = 6.2831853f * (static_cast<f32>(i) + 0.5f) / 8.0f;
        const Entity lamp = node({10.0f * std::cos(angle), -2.8f, -1.0f + 8.0f * std::sin(angle)}, 1.0f, kNullEntity);
        world.Add(lamp, Light{static_cast<u32>(LightType::Point), accents[i % 4], 6.0f, 5.0f, 0.0f, 0.0f});
    }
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
    m_renderer = std::make_unique<SceneRenderer>(*m_resources, *m_shaders, m_shadingModel, m_gpu.SurfaceFormat());
    if (!m_renderer->IsValid()) {
        return false;
    }
    const MeshUploadResult sphere = m_renderer->Meshes().AddMesh(CreateUvSphere(0.5f, 40, 20));
    const MeshUploadResult box = m_renderer->Meshes().AddMesh(CreateBox());
    if (!sphere.ok || !box.ok) {
        VT_LOG_ERROR("demo meshes: {}{}", sphere.error, box.error);
        return false;
    }
    BuildScene(sphere.primitives[0], box.primitives[0], CreateBrickRelief());
    return LoadColumnModel();
}

bool SceneDemoApp::LoadColumnModel() {
    // The OBJ asset path: import (OBJ + MTL), upload meshes, materials and the MTL `disp` height map
    // (decoded, resampled and turned into a cone map), then instantiate. The files are embedded under
    // /assets (runtime/assets, generated by tools/generate_demo_assets.py).
    NativeFileReader files;
    const std::optional<std::string> obj = files.ReadText("/assets/column.obj");
    if (!obj) {
        VT_LOG_ERROR("demo: /assets/column.obj is missing");
        return false;
    }
    const ObjImportResult imported = ObjImporter::Import(*obj, "/assets", &files);
    if (!imported.success) {
        VT_LOG_ERROR("demo: column.obj: {}", imported.error);
        return false;
    }
    m_uploader = std::make_unique<ModelUploader>(m_renderer->Meshes(), m_materials, m_renderer->Conemaps());
    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    ModelUploadResult uploaded = m_uploader->Upload(imported.model, "/assets", &files, encoder);
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1);
    for (const std::string& warning : imported.model.warnings) {
        VT_LOG_WARN("demo: column.obj: {}", warning);
    }
    for (const std::string& warning : uploaded.warnings) {
        VT_LOG_WARN("demo: column upload: {}", warning);
    }
    if (!uploaded.ok) {
        VT_LOG_ERROR("demo: column upload: {}", uploaded.error);
        return false;
    }
    m_column = std::move(uploaded.model);
    ModelInstanceOptions options;
    options.transform.position = {5.5f, -3.3f, 4.0f};
    InstantiateModel(*m_world, m_column, options);
    VT_LOG_INFO("model: column.obj, {} parts, {} materials, {} relief maps", m_column.parts.size(),
                m_column.materials.size(), m_column.reliefLayers.size());
    return true;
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

    RenderView view;
    view.width = m_gpu.Width();
    view.height = m_gpu.Height();
    const f32 aspect = static_cast<f32>(view.width) / static_cast<f32>(view.height);
    view.view = glm::lookAt(glm::vec3(0, 9.0f, 14.0f), glm::vec3(0, 0, -1.5f), glm::vec3(0, 1, 0));
    view.projection = glm::perspective(glm::radians(50.0f), aspect, kCameraNear, 200.0f);
    view.seconds = static_cast<f32>(frame.timeSeconds);
    view.delta = static_cast<f32>(frame.timeSeconds - m_lastTime);
    view.frameIndex = m_frameIndex++;
    view.ambient = glm::vec3(0.02f);
    view.exposure = 1.0f;
    view.debugMode = m_debugMode;
    // --verteron-bg #0b0d12, linear (the tone curve maps it back to roughly the same shade).
    view.clearColor = {SrgbToLinear(0x0b / 255.0f), SrgbToLinear(0x0d / 255.0f), SrgbToLinear(0x12 / 255.0f), 1.0f};
    m_lastTime = frame.timeSeconds;

    m_renderer->Update(*m_sync, *m_lightSync, m_materials, lightsChanged, view);
    if (!m_loggedScene) {
        m_loggedScene = true;
        VT_LOG_INFO("scene: {} nodes, {} levels, {} renderables, {} draw batches, {} lights, {} shadow views, "
                    "shading: {}",
                    stats.nodes, stats.levels, m_renderer->RenderableCount(), m_renderer->BatchCount(),
                    m_lightSync->Lights().size(), m_renderer->ShadowViewCount(), m_renderer->ShadingModel().Name());
    }

    const wgpu::Texture target = m_gpu.AcquireSurfaceTexture();
    if (!target) {
        return true;
    }
    if (m_frameIndex == 30) {
        m_renderer->RequestStatistics();
    }
    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    m_renderer->Render(encoder, view, target.CreateView());
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1);
    m_renderer->AfterSubmit();
    if (!m_loggedVisible && m_renderer->LastVisibleCount()) {
        m_loggedVisible = true;
        VT_LOG_INFO("culling: {} of {} renderables visible", *m_renderer->LastVisibleCount(),
                    m_renderer->RenderableCount());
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
    if (m_uploader) {
        m_uploader->Release(m_column);
        m_uploader.reset();
    }
    m_renderer.reset();
    m_shaders.reset();
    m_resources.reset(); // destroys everything retired
    m_lightSync.reset();
    m_sync.reset();
    m_world.reset();
    m_gpu.Shutdown();
}

} // namespace vt
