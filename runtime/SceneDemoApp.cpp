#include "SceneDemoApp.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <variant>

#include <glm/gtc/matrix_transform.hpp>

#include "core/Log.h"
#include "scene/Animation.h"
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
// Debug view from the page URL (?debug=relief-steps | relief-height | relief-cone | light-count | normals |
// unlit | no-materials).
EM_JS(int, vt_debug_view_param, (), {
    const names = ['none', 'relief-steps', 'relief-height', 'relief-cone', 'light-count', 'normals', 'unlit',
                   'no-materials'];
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
    case RenderDebugMode::Normals:
        return "normals";
    case RenderDebugMode::Unlit:
        return "unlit";
    case RenderDebugMode::NoMaterials:
        return "no-materials";
    case RenderDebugMode::None:
        break;
    }
    return "none";
}



} // namespace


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



bool SceneDemoApp::CreateRenderer() {
    const wgpu::Device& device = m_gpu.Device();
    m_resources = std::make_unique<GpuResources>(device, m_gpu.Queue());
    m_shaders = std::make_unique<ShaderCompiler>(device, m_shaderSource);
    m_renderer = std::make_unique<SceneRenderer>(*m_resources, *m_shaders, m_shadingModel, m_gpu.SurfaceFormat());
    if (!m_renderer->IsValid()) {
        return false;
    }
    m_uploader = std::make_unique<ModelUploader>(m_renderer->Meshes(), m_materials, m_renderer->Conemaps());
    if (!m_demo.CreateAssets(*m_renderer, *m_resources, device, m_materials, *m_uploader, m_catalog)) {
        return false;
    }
    m_demo.BuildEntities(*m_world, m_catalog);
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
    if (m_frameIndex > 0) {
        UpdateSpin(*m_world, 1.0f / 60.0f);
    }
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
        for (AssetCatalog::Model& model : m_catalog.Models()) {
            m_uploader->Release(model.model);
        }
        m_catalog.Clear();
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
