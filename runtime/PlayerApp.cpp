#include "PlayerApp.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <type_traits>
#include <variant>

#include <glm/gtc/matrix_transform.hpp>

#include "asset/FileReader.h"
#include "asset/GamePackage.h"
#include "core/Log.h"
#include "core/serialization/Json.h"
#include "animation/Animator.h"
#include "scene/Animation.h"
#include "scene/CameraView.h"
#include "scene/SceneComponents.h"
#include "platform/PlatformServices.h"
#include "scene/Particles.h"
#include "scene/SceneSerializer.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt {

namespace {

#if VT_PLATFORM_WEB
// Shows a message in the page (the HTML shell provides window.verteronShowError).
EM_JS(void, vt_show_page_error, (const char* message), {
    if (window.verteronShowError) {
        // The first line is the title, the rest (if any) the explanation below it.
        const text = UTF8ToString(message);
        const lines = text.split('\n');
        let details;
        if (lines.length > 1) {
            const box = document.createElement('div');
            for (const line of lines.slice(1)) {
                const paragraph = document.createElement('p');
                paragraph.textContent = line;
                box.appendChild(paragraph);
            }
            details = box.innerHTML;
        }
        window.verteronShowError(lines[0], details);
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

#if VT_PLATFORM_WEB
EM_JS(void, vt_player_set_title, (const char* title), { document.title = UTF8ToString(title); });
#else
void vt_player_set_title(const char*) {}
#endif

// Game code workers (parallel queries), as in the editor.
constexpr u32 kMaxGameWorkers = 4;
// Longest game step: after a stall (hidden tab, slow frame) the game slows down instead of jumping.
constexpr f32 kMaxGameDelta = 0.1f;

std::optional<std::vector<u8>> ReadBinary(const std::string& path) {
    NativeFileReader reader;
    std::optional<std::string> text = reader.ReadText(path);
    if (!text) {
        return std::nullopt;
    }
    return std::vector<u8>(text->begin(), text->end());
}

} // namespace


bool PlayerApp::Init(u32 width, u32 height) {
    RegisterSceneComponents(m_registry);
    m_world = std::make_unique<World>(m_registry);
    m_sync = std::make_unique<SceneSync>(*m_world);
    m_lightSync = std::make_unique<LightSync>(*m_world);
    m_debugMode = DebugViewFromPage();
    if (m_debugMode != RenderDebugMode::None) {
        VT_LOG_INFO("debug view: {}", DebugViewName(m_debugMode));
    }
    if (!OpenPackage()) {
        m_stage = Stage::Failed;
    }
    m_gpu.Initialize("#canvas", width, height);
    return m_gpu.State() != GpuState::Failed;
}

bool PlayerApp::OpenPackage() {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(kPlayerPackagePath, ec)) {
        VT_LOG_INFO("player: no game package, showing the engine demo");
        return true;
    }
    std::string error;
    {
        const std::optional<std::vector<u8>> package = ReadBinary(kPlayerPackagePath);
        if (!package || !ExtractPackage(*package, kPlayerProjectRoot, error)) {
            Fail("The game package is damaged: " + (package ? error : std::string("it cannot be read")));
            return false;
        }
    }
    fs::remove(kPlayerPackagePath, ec); // unpacked: free the memory of the in-memory file
    NativeFileReader reader;
    const std::optional<std::string> text = reader.ReadText(std::string(kPlayerProjectRoot) + "/" + std::string(kPackageManifest));
    if (!text) {
        Fail("The game package has no project.json.");
        return false;
    }
    GameManifestResult manifest = ParseGameManifest(*text);
    if (!manifest.ok) {
        Fail("The game package is not valid: " + manifest.error);
        return false;
    }
    m_manifest = std::move(manifest.manifest);
    if (!m_manifest->name.empty()) {
        vt_player_set_title(m_manifest->name.c_str());
    }
    VT_LOG_INFO("player: game '{}' (exported by Verteron {})", m_manifest->name,
                m_manifest->engine.empty() ? "?" : m_manifest->engine);
    return true;
}

void PlayerApp::Fail(const std::string& message) {
    VT_LOG_ERROR("player: {}", message);
    m_stage = Stage::Failed;
    if (!m_failureReported) {
        m_failureReported = true;
        ShowPageError(message);
    }
}

bool PlayerApp::CreateRenderer() {
    const wgpu::Device& device = m_gpu.Device();
    m_resources = std::make_unique<GpuResources>(device, m_gpu.Queue());
    m_shaders = std::make_unique<ShaderCompiler>(device, m_shaderSource);
    m_renderer = std::make_unique<SceneRenderer>(*m_resources, *m_shaders, m_shadingModel, m_gpu.SurfaceFormat());
    if (const std::optional<std::vector<u8>> font = ReadBinary(kUiFontPath); font && m_uiFont.Load(*font)) {
        m_renderer->Ui().SetFont(m_uiFont);
    } else {
        VT_LOG_WARN("player: the UI font {} could not be loaded; UI text is not drawn", kUiFontPath);
    }
    if (!m_renderer->IsValid()) {
        return false;
    }
    m_uploader = std::make_unique<ModelUploader>(m_renderer->Meshes(), m_materials, m_renderer->Conemaps());
    m_sweeps = std::make_unique<SweepSync>(m_renderer->Geometry());
    // The demo assets are the built-in ones (box, sphere, default material) that any scene may use.
    DemoSceneOptions options;
    options.verifyConemap = !m_manifest.has_value(); // the demo doubles as the CI check of the GPU conemap
    options.verifyGeometry = !m_manifest.has_value();
    return m_demo.CreateAssets(*m_renderer, *m_resources, device, m_materials, *m_uploader, m_catalog, m_geometry,
                               options);
}

bool PlayerApp::StartContent() {
    if (!m_manifest) {
        m_demo.BuildEntities(*m_world, m_catalog);
        m_stage = Stage::Playing;
        return true;
    }
    m_projectAssets = std::make_unique<ProjectAssets>(*m_resources, m_gpu.Device(), *m_uploader, m_catalog,
                                                      kPlayerProjectRoot);
    const ProjectAssetsResult assets = m_projectAssets->LoadAll(*m_world);
    for (const std::string& failed : assets.failed) {
        VT_LOG_WARN("player: model {} could not be imported", failed);
    }
    m_projectGeometry = std::make_unique<ProjectGeometry>(m_geometry, m_renderer->Geometry(), m_catalog, kPlayerProjectRoot);
    for (const std::string& failed : m_projectGeometry->LoadAll().failed) {
        VT_LOG_WARN("player: {} could not be read", failed);
    }
    m_projectAnimations = std::make_unique<ProjectAnimations>(m_animations, m_catalog, kPlayerProjectRoot);
    for (const std::string& failed : m_projectAnimations->LoadAll().failed) {
        VT_LOG_WARN("player: {} could not be read", failed);
    }
    if (m_manifest->module.empty()) {
        return StartGame();
    }
    const std::optional<std::vector<u8>> module = ReadBinary(std::string(kPlayerProjectRoot) + "/" + m_manifest->module);
    if (!module) {
        Fail("The game package lacks its game module (" + m_manifest->module + ").");
        return false;
    }
    if (!ModuleLoader::IsSupported()) {
        Fail("This platform cannot load game modules.");
        return false;
    }
    m_jobs = std::make_unique<JobSystem>(std::min(JobSystem::DefaultWorkerCount(), kMaxGameWorkers));
    m_loader = std::make_unique<ModuleLoader>(HeapFor(MemoryTag::UserModule), m_jobs.get());
    m_game = std::make_unique<GameCode>(*m_world, *m_loader, m_jobs.get());
    m_game->Host().SetInputMap(&m_inputMap);
    m_game->Host().SetGeometry(&m_geometry);
    m_game->Host().SetAnimations(&m_animations);
    m_game->Host().SetCatalog(&m_catalog);
    std::string error;
    if (!m_game->BeginLoad(*module, "game", error)) {
        Fail("The game code could not be loaded: " + error);
        return false;
    }
    m_stage = Stage::LoadingCode;
    return true;
}

bool PlayerApp::StartGame() {
    const std::string path = std::string(kPlayerProjectRoot) + "/" + m_manifest->scene;
    NativeFileReader reader;
    // The project's input map (optional: without it no input action fires).
    if (const std::optional<std::string> inputMap =
            reader.ReadText(std::string(kPlayerProjectRoot) + "/" + kInputMapPath)) {
        JsonValue json;
        std::string error;
        std::vector<std::string> warnings;
        if (!ParseJson(*inputMap, json, error) || !LoadInputMap(json, m_inputMap, error, &warnings)) {
            VT_LOG_WARN("player: {}: {} (no input actions)", kInputMapPath, error);
        }
        for (const std::string& warning : warnings) {
            VT_LOG_WARN("player: {}: {}", kInputMapPath, warning);
        }
    }
    const std::optional<std::string> text = reader.ReadText(path);
    if (!text) {
        Fail("The game package lacks its scene (" + m_manifest->scene + ").");
        return false;
    }
    JsonValue json;
    std::string error;
    if (!ParseJson(*text, json, error)) {
        Fail(m_manifest->scene + ": " + error);
        return false;
    }
    SceneLoadResult loaded = LoadScene(*m_world, json, m_catalog);
    if (!loaded.ok) {
        Fail(m_manifest->scene + ": " + loaded.error);
        return false;
    }
    for (const std::string& warning : loaded.warnings) {
        VT_LOG_WARN("player: {}: {}", m_manifest->scene, warning);
    }
    std::vector<std::string> physicsWarnings;
    m_scenePhysics = LoadScenePhysics(json.Find("physics"), &physicsWarnings);
    for (const std::string& warning : physicsWarnings) {
        VT_LOG_WARN("player: {}: {}", m_manifest->scene, warning);
    }
    for (const PendingComponent& pending : loaded.unknown) {
        VT_LOG_WARN("player: {}: component {} is not registered by the game code (skipped)", m_manifest->scene,
                    pending.type);
    }
    m_startSnapshot.Clear();
    m_startSnapshot.CaptureAll(*m_world); // for the game code's ResetScene
    if (m_game) {
        m_game->BeginPlay();
    }
    VT_LOG_INFO("player: game running ({} entities, {} game systems)", m_world->EntityCount(),
                m_game ? m_game->Host().Systems().size() : 0u);
    m_stage = Stage::Playing;
    return true;
}

bool PlayerApp::Frame(const FrameInfo& frame) {
    switch (m_gpu.State()) {
    case GpuState::Ready:
        break;
    case GpuState::Failed:
    case GpuState::Lost:
        if (!m_failureReported) {
            m_failureReported = true;
            if (m_gpu.State() == GpuState::Lost && m_resources) {
                VT_LOG_ERROR("GPU device lost; submissions before it (oldest first): {}",
                             m_resources->DescribeRecentSubmissions());
            }
            ShowPageError(m_gpu.State() == GpuState::Lost ? GpuLostMessage(m_gpu.LostReason()) : m_gpu.FailureReason());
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
    if (m_stage == Stage::Failed) {
        return true;
    }
    if (!m_resources) {
        if (!CreateRenderer()) {
            ShowPageError("Failed to create the renderer (see the browser console for shader errors).");
            return false;
        }
        if (!StartContent()) {
            return true;
        }
    }
    if (m_stage == Stage::LoadingCode) {
        std::string error;
        switch (m_game->PollLoad(error)) {
        case GameCode::LoadProgress::Compiling:
        case GameCode::LoadProgress::Idle:
            return true;
        case GameCode::LoadProgress::Failed:
            Fail("The game code could not be loaded: " + error);
            return true;
        case GameCode::LoadProgress::Ready:
            if (!m_game->FinishLoad(error)) {
                Fail("The game code could not be loaded: " + error);
                return true;
            }
            if (!StartGame()) {
                return true;
            }
            break;
        }
    }

    // Game logic, then the change upload. The demo uses a fixed step per frame (not wall-clock time) so
    // that a given frame always looks the same: screenshots and the CI check are reproducible.
    f32 delta = 1.0f / 60.0f;
    if (m_manifest) {
        delta = m_lastTime < 0.0 ? 0.0f : std::clamp(static_cast<f32>(frame.timeSeconds - m_lastTime), 0.0f, kMaxGameDelta);
    }
    if ((m_frameIndex > 0 || m_manifest) && !m_physics) {
        m_physics = std::make_unique<PhysicsScene>(); // before the game code's Start systems
        m_physics->SetScenePhysics(m_scenePhysics);
        m_physics->Sync(*m_world);
    }
    if (m_game) {
        m_game->Host().SetPhysics(m_physics.get());
    }
    // The world runs at the game code's time scale (it may change it this frame; that applies from the next).
    const f32 gameDelta = delta;
    delta *= m_game ? m_game->Host().TimeScale() : 1.0f;
    if (m_frameIndex > 0 || m_manifest) {
        // UI input before the game code, which reads the buttons' `clicked` and the sliders' `changed`.
        const glm::vec2 screen(static_cast<f32>(m_gpu.Width()), static_cast<f32>(m_gpu.Height()));
        UpdateUiInput(*m_world, LayoutUi(*m_world, screen, VisibilityView::Game), m_uiPointer, m_uiInput);
        m_uiPointer.ClearEdges();
        UpdateSpin(*m_world, delta);
        UpdatePathFollowers(*m_world, m_geometry, delta);
    }
    if (m_game && m_game->Loaded() && !m_game->Failed()) {
        std::string error;
        m_game->Host().SetPointerLocked(platform::IsPointerLocked());
        if (!m_game->Update(gameDelta, error)) {
            VT_LOG_ERROR("game: {}", error); // the game's systems stop; the scene keeps rendering
        }
        if (const std::optional<bool> lock = m_game->Host().TakePointerLockRequest()) {
            platform::SetPointerLock(*lock);
        }
    }
    if (m_game) {
        m_game->Host().EndInputFrame(); // this frame's presses, releases and movement were read
    }
    if (m_frameIndex > 0 || m_manifest) {
        UpdateAnimators(*m_world, m_animations, delta); // after the game code (it may start or seek clips)
    }
    if (m_physics) {
        m_physics->Update(*m_world, delta); // after the game code: it sees this frame's moves and forces
    }
    if (m_game && m_game->Host().TakeSceneResetRequest()) {
        ResetScene();
    }
    RenderFrame(frame, delta);
    return true;
}

void PlayerApp::ResetScene() {
    // The game code's ResetScene: the scene as the game started, new bodies (made next frame, before the
    // Start systems), no particles.
    if (!m_startSnapshot.RestoreExact(*m_world)) {
        VT_LOG_WARN("player: some entities could not be restored by the scene reset");
    }
    m_game->Host().SetPhysics(nullptr);
    m_physics.reset();
    m_particleSync.Clear();
    m_renderer->ResetParticles();
    m_game->BeginPlay(false);
    VT_LOG_INFO("player: scene reset by the game code");
}

void PlayerApp::RenderFrame(const FrameInfo& frame, f32 delta) {
    // GPU load protection: no new work while earlier frames are still queued, lighter rendering after slow ones.
    if (!UpdateGpuLoad(m_gpuLoad, *m_resources)) {
        m_lastTime = frame.timeSeconds; // the game still advanced this frame
        return;
    }
    m_lightSync->SetDirectionalOnly(!m_gpuLoad.LocalLightsAllowed());
    m_lightSync->SetShadowsEnabled(m_gpuLoad.ShadowsAllowed());
    m_renderer->SetParticleFraction(m_gpuLoad.ParticleFraction());
    m_renderer->Geometry().Sync(m_geometry);
    m_sweeps->Update(*m_world, m_geometry); // before the scene upload: it may point MeshRenderers at new meshes
    const SceneSyncStats stats = m_sync->Sync();
    const bool lightsChanged = m_lightSync->Sync(*m_sync);

    RenderView view;
    view.width = m_gpu.Width();
    view.height = m_gpu.Height();
    const f32 aspect = static_cast<f32>(view.width) / static_cast<f32>(std::max(view.height, 1u));
    if (const std::optional<CameraView> camera = FindActiveCamera(*m_world, aspect)) {
        view.view = camera->view;
        view.projection = camera->projection;
    } else {
        if (!m_warnedNoCamera) {
            m_warnedNoCamera = true;
            VT_LOG_WARN("player: the scene has no active camera; using a default view");
        }
        Camera fallback;
        fallback.fovDegrees = 50.0f;
        const glm::vec3 eye(0.0f, 9.0f, 14.0f);
        view.view = glm::lookAt(eye, glm::vec3(0, 0, -1.5f), glm::vec3(0, 1, 0));
        view.projection = MakeCameraView(fallback, glm::mat4(1.0f), aspect).projection;
    }
    view.seconds = static_cast<f32>(frame.timeSeconds);
    view.delta = delta;
    view.frameIndex = m_frameIndex++;
    view.ambient = SceneAmbient(*m_world);
    view.exposure = 1.0f;
    view.debugMode = m_debugMode;
    // --verteron-bg #0b0d12, linear (the tone curve maps it back to roughly the same shade).
    view.clearColor = {SrgbToLinear(0x0b / 255.0f), SrgbToLinear(0x0d / 255.0f), SrgbToLinear(0x12 / 255.0f), 1.0f};
    m_lastTime = frame.timeSeconds;

    CollectCurveDraws(*m_world, true, m_curveDraws);
    m_renderer->SetCurveDraws(m_curveDraws);
    // Particles: the emitters spawn for this frame's step (bursts are consumed); the GPU simulates and draws.
    m_particleSync.Update(*m_world, delta, VisibilityView::Game, true, m_particleDraws);
    m_renderer->SetParticleDraws(m_particleDraws);
    const glm::vec2 screen(static_cast<f32>(view.width), static_cast<f32>(view.height));
    BuildUiDraws(*m_world, LayoutUi(*m_world, screen, VisibilityView::Game), screen, &m_uiFont, m_uiDraws);
    m_renderer->SetUiDraws(m_uiDraws, true);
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
        return;
    }
    if (m_frameIndex == 30) {
        m_renderer->RequestStatistics();
    }
    wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    m_renderer->Render(encoder, view, target.CreateView());
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1, "frame", true);
    m_renderer->AfterSubmit();
    if (!m_loggedVisible && m_renderer->LastVisibleCount()) {
        m_loggedVisible = true;
        VT_LOG_INFO("culling: {} of {} renderables visible", *m_renderer->LastVisibleCount(),
                    m_renderer->RenderableCount());
    }
    m_gpu.Present();
    m_resources->CollectGarbage();
}

void PlayerApp::OnEvent(const Event& event) {
    std::visit(
        [this](const auto& e) {
            using T = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<T, ResizeEvent>) {
                m_gpu.Resize(e.width, e.height);
            } else if constexpr (std::is_same_v<T, KeyEvent>) {
                if (m_game) {
                    m_game->Host().SetKeyDown(e.keyCode, e.pressed);
                }
            } else if constexpr (std::is_same_v<T, MouseMoveEvent>) {
                m_uiPointer.position = {e.x, e.y};
                m_uiPointer.inside = true;
                if (m_game) {
                    m_game->Host().Input().SetMousePosition({e.x, e.y}, true);
                    m_game->Host().Input().AddMouseDelta({e.deltaX, e.deltaY});
                }
            } else if constexpr (std::is_same_v<T, MouseWheelEvent>) {
                if (m_game) {
                    m_game->Host().Input().AddWheel({e.deltaX, e.deltaY});
                }
            } else if constexpr (std::is_same_v<T, MouseButtonEvent>) {
                if (m_game && e.button != MouseButton::Other) {
                    const InputMouseButton button = e.button == MouseButton::Left    ? InputMouseButton::Left
                                                    : e.button == MouseButton::Right ? InputMouseButton::Right
                                                                                     : InputMouseButton::Middle;
                    m_game->Host().Input().SetMousePosition({e.x, e.y}, true);
                    m_game->Host().Input().SetMouseButton(button, e.pressed);
                }
                if (e.button == MouseButton::Left) {
                    m_uiPointer.position = {e.x, e.y};
                    m_uiPointer.inside = true;
                    // The edges count even when press and release fall between two frames (UiPointer).
                    m_uiPointer.down = e.pressed;
                    (e.pressed ? m_uiPointer.pressed : m_uiPointer.released) = true;
                }
            } else if constexpr (std::is_same_v<T, FocusEvent>) {
                if (!e.focused) {
                    m_uiPointer.down = false;
                }
                if (m_game && !e.focused) {
                    m_game->Host().ClearKeys(); // no key stays held while the page is in the background
                }
            }
        },
        event);
}

void PlayerApp::Shutdown() {
    m_game.reset(); // unloads the module (its components) before the world goes
    m_loader.reset();
    m_jobs.reset();
    if (m_projectAssets) {
        m_projectAssets->ReleaseAll();
        m_projectAssets.reset();
    }
    if (m_projectGeometry) {
        m_projectGeometry->ReleaseAll();
        m_projectGeometry.reset();
    }
    if (m_projectAnimations) {
        m_projectAnimations->ReleaseAll();
        m_projectAnimations.reset();
    }
    m_animations.Clear();
    m_sweeps.reset(); // releases the sweep meshes while the mesh pool is alive
    m_geometry.Clear();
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
