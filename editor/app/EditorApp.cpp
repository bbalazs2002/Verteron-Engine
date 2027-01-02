#include "app/EditorApp.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <type_traits>
#include <variant>

#include <imgui.h>
#include <imgui_impl_wgpu.h>

#include "asset/FileReader.h"
#include "asset/ImageDecoder.h"
#include "core/EditorSelfTest.h"
#include "core/SampleGame.h"
#include "core/EditorTheme.h"
#include "core/Format.h"
#include "core/Log.h"
#include "panels/BuiltinPanels.h"
#include "platform/PlatformServices.h"
#include "animation/Animator.h"
#include "scene/Animation.h"
#include "scene/CameraView.h"
#include "scene/Particles.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt::editor {

namespace {

#if VT_PLATFORM_WEB
EM_JS(void, vt_editor_show_error, (const char* message), {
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
// What the page knows about the moments before a lost GPU device (the pointer lock request, see WebPlatform).
EM_JS(char*, vt_editor_loss_context, (), {
    let text = "";
    const at = globalThis.verteronPointerLockAt;
    if (typeof at === "number" && performance.now() - at < 30000) {
        text = "The game asked for the pointer lock " + ((performance.now() - at) / 1000).toFixed(1) +
               " s before (raw mouse movement " + (globalThis.verteronPointerLockRaw ? "on" : "off") +
               "; ?rawpointer=0 in the URL turns it off).";
    }
    return stringToNewUTF8(text);
});
EM_JS(void, vt_editor_ready, (), {
    if (window.verteronEditorReady) {
        window.verteronEditorReady();
    }
});
void ShowPageError(const std::string& message) {
    vt_editor_show_error(message.c_str());
}
std::string PageLossContext() {
    char* text = vt_editor_loss_context();
    std::string result = text != nullptr ? text : "";
    std::free(text);
    return result;
}
#else
void ShowPageError(const std::string&) {}
void vt_editor_ready() {}
std::string PageLossContext() { return {}; }
#endif

EditorApp* g_editorApp = nullptr; // for the page's autosave call

} // namespace

EditorApp::EditorApp() {
    g_editorApp = this;
}

EditorApp::~EditorApp() {
    if (g_editorApp == this) {
        g_editorApp = nullptr;
    }
}

bool EditorApp::AutosaveNow() {
    if (!m_project || m_project->Saving() || !ProjectDirty() || m_context->Mode() != EditorMode::Edit) {
        return false;
    }
    SaveProject(SaveKind::Autosave, {}, {});
    return m_project->Saving();
}

bool EditorApp::Init(u32 width, u32 height) {
    m_log = std::make_shared<LogBuffer>();
    InstallLogCapture(m_log);
    m_width = std::max(width, 1u);
    m_height = std::max(height, 1u);
    // Every component the editor can show, add or serialize (the Details panel lists the registry).
    RegisterSceneComponents(m_registry);
    m_world = std::make_unique<World>(m_registry);
    m_sync = std::make_unique<SceneSync>(*m_world);
    m_lights = std::make_unique<LightSync>(*m_world);
    m_gpu.Initialize("#canvas", m_width, m_height);
    return m_gpu.State() != GpuState::Failed;
}

bool EditorApp::CreateEditor() {
    const wgpu::Device& device = m_gpu.Device();
    m_resources = std::make_unique<GpuResources>(device, m_gpu.Queue());
    m_shaders = std::make_unique<ShaderCompiler>(device, m_shaderSource);
    // ?gpu=noparticles,nolights,noshadows,noocclusion: diagnostics for a lost GPU device (which part causes it).
    GpuDiagnostics& diagnostics = m_gpuDiagnostics;
    diagnostics.options = platform::QueryParameter("gpu");
    const auto option = [&](std::string_view name) { return diagnostics.options.find(name) != std::string::npos; };
    diagnostics.noParticles = option("noparticles");
    diagnostics.noLights = option("nolights");
    diagnostics.noShadows = option("noshadows");
    diagnostics.noOcclusion = option("noocclusion");
    m_gpuLoad.SetEnabled(!option("noprotection"));
    m_gpuLoad.SetAdaptiveParticles(option("adaptive"));
    const bool oneSubmission = option("onesubmit"); // the scene passes in one submission (as the player does)
    if (!diagnostics.options.empty()) {
        VT_LOG_WARN("GPU diagnostics: ?gpu={} (particles {}, point and spot lights {}, shadows {}, occlusion culling {})",
                    diagnostics.options, diagnostics.noParticles ? "off" : "on", diagnostics.noLights ? "off" : "on",
                    diagnostics.noShadows ? "off" : "on", diagnostics.noOcclusion ? "off" : "on");
    }
    m_lights->SetDirectionalOnly(diagnostics.noLights);
    m_lights->SetShadowsEnabled(!diagnostics.noShadows);
    SceneRendererSettings rendererSettings;
    rendererSettings.occlusionCulling = !diagnostics.noOcclusion;
    m_renderer = std::make_unique<SceneRenderer>(*m_resources, *m_shaders, m_shadingModel, m_gpu.SurfaceFormat(),
                                                 rendererSettings);
    if (!m_renderer->IsValid()) {
        return false;
    }
    // Each scene pass in its own labelled submission: after a device loss the report names the unfinished pass.
    m_renderer->SetSplitSubmissions(!oneSubmission);
    m_uploader = std::make_unique<ModelUploader>(m_renderer->Meshes(), m_materials, m_renderer->Conemaps());
    DemoSceneOptions options;
    options.verifyConemap = false; // the runtime CI checks cover these; keeps the editor start fast
    options.verifyGeometry = false;
    if (!m_demo.CreateAssets(*m_renderer, *m_resources, device, m_materials, *m_uploader, m_catalog, m_geometry,
                             options)) {
        return false;
    }
    // The game UI's font: Inter from the editor's own fonts.
    {
        NativeFileReader reader;
        const std::optional<std::string> ttf = reader.ReadText("/editor/fonts/Inter-Regular.ttf");
        if (ttf && m_uiFont.Load(std::span<const u8>(reinterpret_cast<const u8*>(ttf->data()), ttf->size()))) {
            m_renderer->Ui().SetFont(m_uiFont);
        } else {
            VT_LOG_WARN("editor: the game UI font could not be loaded; UI text is not drawn");
        }
    }
    m_viewport = std::make_unique<ViewportRenderer>(*m_resources, *m_shaders, *m_renderer, *m_sync, *m_lights,
                                                    m_materials, m_gpu.SurfaceFormat());
    if (!m_viewport->IsValid()) {
        return false;
    }

    m_geometryEditor = std::make_unique<GeometryEditor>(m_geometry, m_catalog, m_renderer->Geometry());
    m_context = std::make_unique<EditorContext>(*m_world, m_catalog);
    m_context->SetViewport(m_viewport.get());
    m_cameraPreview = std::make_unique<CameraPreviewRenderer>(*m_resources, *m_renderer, m_gpu.SurfaceFormat());
    m_context->SetCameraPreview(m_cameraPreview.get());
    m_context->SetGpuLoad(&m_gpuLoad);
    m_context->SetGeometry(m_geometryEditor.get());
    m_animationEditor = std::make_unique<AnimationEditor>(m_animations, m_catalog);
    m_context->SetAnimation(m_animationEditor.get());
    m_context->AddSystem([](World& world, f32 delta) { UpdateSpin(world, delta); });
    m_context->AddSystem([this](World& world, f32 delta) { UpdatePathFollowers(world, m_geometry, delta); });
    m_context->AddSystem([this](World& world, f32 delta) { UpdateAnimators(world, m_animations, delta); });
    // Physics last: it sees what the game code and the systems above moved this frame.
    m_context->AddSystem([this](World& world, f32 delta) {
        if (m_physics) {
            if (m_physicsRevision != m_context->ScenePhysicsRevision()) { // edited in the Physics panel while playing
                m_physicsRevision = m_context->ScenePhysicsRevision();
                m_physics->SetScenePhysics(m_context->GetScenePhysics());
            }
            m_physics->Update(world, delta);
        }
    });
    m_sweeps = std::make_unique<SweepSync>(m_renderer->Geometry());
    const std::optional<BridgeInfo> bridge = WebProjectHost::Query();

    // ImGui: context, theme, fonts, platform glue, WebGPU renderer.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.ConfigDragClickToInputText = true;
    m_context->UiScale().Load();
    const f32 dpi = std::clamp(platform::DevicePixelRatio(), 1.0f, 3.0f);
    m_appliedScale = dpi * m_context->UiScale().Value();
    EditorTheme::Apply(m_appliedScale);
    EditorTheme::LoadFonts("/editor/fonts", m_appliedScale);
    m_platform.Init(m_width, m_height);
    ImGui_ImplWGPU_InitInfo init;
    init.Device = device.Get();
    init.NumFramesInFlight = 3;
    init.RenderTargetFormat = static_cast<WGPUTextureFormat>(m_gpu.SurfaceFormat());
    if (!ImGui_ImplWGPU_Init(&init)) {
        return false;
    }
    m_imguiReady = true;

    RegisterBuiltinPanels(m_panels, m_log);
    m_shell = std::make_unique<EditorShell>(*m_context, m_panels);
    m_gameCode = std::make_unique<GameCodeController>(*m_context, m_catalog);
    m_gameCode->SetGeometry(&m_geometry);
    m_gameCode->SetAnimations(&m_animations);
    m_gameCode->SetCatalog(&m_catalog);
    m_shell->SetActions({[this] { NewScene(); }, [this] { LoadDemoScene(); }, {}}); // Spire: once a project is open
    if (bridge) {
        OpenProject(*bridge);
    } else {
        LoadDemoScene();
    }
    m_shell->LoadLayout();
    CreateBrandTexture();
    if (const std::string check = platform::QueryParameter("selftest");
        check == "project-save" || check == "project-load" || check == "game-code") {
        m_projectCheck = check == "project-save" ? ProjectCheck::Save
                         : check == "project-load" ? ProjectCheck::Load
                                                   : ProjectCheck::GameCode;
        if (!m_project) {
            VT_LOG_ERROR("editor selftest: {} needs the editor page of a project", check);
            m_projectCheck = ProjectCheck::None;
        }
    } else if (check == "1") {
        m_selfTest = std::make_unique<EditorSelfTest>();
        VT_LOG_INFO("editor selftest: starting");
    } else if (check == "demo-panels" && !m_project) {
        // For the CI screenshot: the project features as the demo shows them (Code Editor, Files; the Uploads
        // panel shares the Content Browser's dock and is covered by the headless shell test).
        m_context->Events().Post(PreviewFileEvent{"src/game.cpp"});
        m_context->Events().Post(BrowseFolderEvent{"assets"});
        VT_LOG_INFO("editor selftest: demo panels opened");
    }
    return true;
}

void EditorApp::CreateBrandTexture() {
    NativeFileReader reader;
    const std::optional<std::string> bytes = reader.ReadText("/editor/brand/verteron-mark-64.png");
    if (!bytes) {
        VT_LOG_WARN("editor: brand mark not found");
        return;
    }
    const ImageDecodeResult decoded = DecodeImage(*bytes, 4);
    if (!decoded.ok) {
        VT_LOG_WARN("editor: brand mark: {}", decoded.error);
        return;
    }
    const Image& image = decoded.image;
    wgpu::TextureDescriptor descriptor;
    descriptor.label = "editor brand mark";
    descriptor.size = {image.width, image.height, 1};
    descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
    descriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
    m_brandTexture = m_gpu.Device().CreateTexture(&descriptor);
    wgpu::TexelCopyTextureInfo destination;
    destination.texture = m_brandTexture;
    wgpu::TexelCopyBufferLayout layout;
    layout.bytesPerRow = image.width * 4;
    layout.rowsPerImage = image.height;
    m_gpu.Queue().WriteTexture(&destination, image.pixels.data(), image.pixels.size(), &layout, &descriptor.size);
    m_brandView = m_brandTexture.CreateView();
    m_shell->SetBrandTexture(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(m_brandView.Get())));
}

void EditorApp::LoadDemoScene() {
    m_context->ReplaceScene([this](World& world) { m_demo.BuildEntities(world, m_catalog); });
    m_context->SetStatus("Demo scene loaded");
    RequestRedraw();
}

void EditorApp::LoadSpire(SpireVariant variant) {
    if (!m_project) {
        return;
    }
    if (m_context->Mode() != EditorMode::Edit) {
        m_context->Stop();
    }
    DemoCopyResult copied = CopyDemoProject(kSpireDemoDir, kProjectRoot);
    if (copied.error.empty()) {
        std::vector<std::string> rewritten; // already among the written files
        copied.error = ApplySpireVariant(variant, kProjectRoot, rewritten);
    }
    if (!copied.error.empty()) {
        VT_LOG_ERROR("editor: Spire: {}", copied.error);
        m_context->SetStatus("Spire could not be loaded (see the Output Log)");
        return;
    }
    const SpireVariantInfo* test = FindSpireVariant(variant);
    m_project->FilesRemoved(copied.removed);
    m_project->FilesWritten(copied.written); // mirrored to a connected folder; saved with the project
    std::vector<std::string> paths;
    for (const std::vector<std::string>* list : {&copied.written, &copied.removed}) {
        for (const std::string& path : *list) {
            if (path != kProjectScene) {
                paths.push_back(path);
            }
        }
    }
    ApplyChangedFiles(paths); // models, curves, clips, the game code (rebuilt)
    LoadInputMapFile();       // the sample's actions, even over unsaved edits: loading it was confirmed
    LoadProjectScene();       // after the assets, so that its references resolve
    MarkProjectSaved();
    ++m_fileChanges; // the working copy differs from the server's save until the project is saved
    m_project->Build();
    const std::string name = test != nullptr ? std::string("Spire (GPU test: ") + test->name + ")" : std::string("Spire");
    m_context->SetStatus(name + " loaded: its game code is building; press Play when it is ready");
    VT_LOG_INFO("editor: {} loaded ({} files written, {} removed)", name, copied.written.size(), copied.removed.size());
}

// ---- Server project --------------------------------------------------------------------------------------

void EditorApp::OpenProject(const BridgeInfo& info) {
    m_project = std::make_unique<ProjectSession>(m_projectHost, info.projectName, info.manualLimit);
    m_autosaveSeconds = std::max(30u, info.autosaveSeconds);
    m_engineVersion = info.engineVersion;
    m_projectAssets = std::make_unique<ProjectAssets>(*m_resources, m_gpu.Device(), *m_uploader, m_catalog, kProjectRoot);
    m_projectGeometry = std::make_unique<ProjectGeometry>(m_geometry, m_renderer->Geometry(), m_catalog, kProjectRoot);
    m_geometryEditor->SetProject(m_projectGeometry.get());
    m_projectAnimations = std::make_unique<ProjectAnimations>(m_animations, m_catalog, kProjectRoot);
    m_animationEditor->SetProject(m_projectAnimations.get());
    m_context->SetProject(m_project.get());
    m_context->SetProjectRoot(kProjectRoot);
    m_shell->SetActions({[this] { NewScene(); }, [this] { LoadDemoScene(); }, [this](SpireVariant variant) { LoadSpire(variant); }});
    m_context->SetFileChangeHandler([this](const FileChangeSet& changes) {
        // The file manager changed the working copy: mirror it to the local folder, then reload what depends
        // on the files (models, curves, game code, the scene) and mark the project dirty.
        m_project->FilesWritten(changes.written);
        m_project->FilesRemoved(changes.removed);
        std::vector<std::string> paths = changes.written;
        paths.insert(paths.end(), changes.removed.begin(), changes.removed.end());
        ApplyChangedFiles(paths);
    });
    ProjectUiActions actions;
    actions.save = [this](SaveKind kind, std::string label, std::string replaceId) {
        SaveProject(kind, std::move(label), std::move(replaceId));
    };
    actions.dirty = [this] { return ProjectDirty(); };
    actions.autoBuild = [this] { return m_gameCode->AutoBuild(); };
    actions.setAutoBuild = [this](bool enabled) { m_gameCode->SetAutoBuild(enabled); };
    actions.gameCodeStatus = [this] { return m_gameCode->StatusText(); };
    actions.exportGame = [this] { ExportGame(); };
    m_projectUi = std::make_unique<ProjectUi>(*m_context, *m_project, std::move(actions));
    m_shell->SetProjectUi(m_projectUi.get());
    VT_LOG_INFO("project: {}", info.projectName);
    LoadProject();
}

void EditorApp::LoadProject() {
    const ProjectAssetsResult assets = m_projectAssets->LoadAll(*m_world);
    (void)assets;
    m_projectGeometry->LoadAll(); // before the scene, which refers to the curves and surfaces by name
    m_projectAnimations->LoadAll(); // likewise the clips
    LoadInputMapFile();
    // The game module first: the scene may hold its components. A module built for another engine is not run:
    // it is built again, and the scene's game components wait for the new module.
    const std::string outdated = GameCodeController::OutdatedModule(kProjectRoot, m_engineVersion);
    m_moduleOutdated = !outdated.empty();
    if (m_moduleOutdated) {
        VT_LOG_WARN("game: the stored game code was built for engine {}; building it for engine {}",
                    outdated == "none" ? std::string("(unknown)") : outdated, m_engineVersion);
        m_project->Build();
    } else {
        m_gameCode->LoadFromProject(kProjectRoot);
    }
    if (!LoadProjectScene()) {
        // A new project starts from the demo scene; the first save writes it into the project.
        LoadDemoScene();
        m_context->SetStatus("New project: starter scene loaded");
        m_savedRevision = ~0ull; // unsaved until the first save
        const std::string starter = GameCodeController::WriteStarterCode(kProjectRoot);
        if (!starter.empty()) {
            std::vector<std::string> written{starter};
            // The actions the starter code asks for, unless the project has an input map already.
            const std::string inputMap = GameCodeController::WriteStarterInputMap(kProjectRoot);
            if (!inputMap.empty()) {
                written.push_back(inputMap);
                LoadInputMapFile();
            }
            m_project->FilesWritten(written); // mirrored to a connected folder; saved with the project
            ++m_fileChanges;
            m_project->Build();
        }
    } else {
        MarkProjectSaved();
        if (m_moduleOutdated) {
            m_context->SetStatus("Game code built for an older engine: rebuilding it; press Play when it is ready");
        }
    }
    ScanInputUsage();
    m_context->ProjectFilesChanged();
    m_nextAutosave = m_now + m_autosaveSeconds;
}

void EditorApp::CreatePhysics() {
    m_physics = std::make_unique<PhysicsScene>();
    m_physics->SetScenePhysics(m_context->GetScenePhysics());
    m_physicsRevision = m_context->ScenePhysicsRevision();
    m_physics->Sync(*m_world);
    m_gameCode->SetPhysics(m_physics.get());
}

void EditorApp::ResetPlay() {
    // The game code asked for a fresh start (ResetScene): the scene as Play captured it, new bodies, no
    // particles, and the Start systems again.
    m_context->RestartPlay();
    m_gameCode->SetPhysics(nullptr);
    m_physics.reset();
    CreatePhysics();
    m_gameCode->RestartPlay();
    m_particleSync.Clear();
    m_renderer->ResetParticles();
    VT_LOG_INFO("editor: scene reset by the game code");
}

bool EditorApp::UpdateParticles(VisibilityView view, f32 delta) {
    // Play and Stop start from no particles; Edit mode previews the selected emitters only (the others are not
    // drawn, so an idle editor stays idle); Pause keeps them still.
    const EditorMode mode = m_context->Mode();
    const bool restart = (mode == EditorMode::Edit) != (m_particleMode == EditorMode::Edit);
    m_particleMode = mode;
    if (restart) {
        m_particleSync.Clear();
        m_renderer->ResetParticles();
    }
    const f32 step = mode == EditorMode::Paused ? 0.0f : mode == EditorMode::Play ? delta * m_gameCode->TimeScale() : delta;
    if (mode == EditorMode::Edit) {
        const Selection& selection = m_context->GetSelection();
        m_particleSync.Update(*m_world, step, view, false, [&](Entity e) { return selection.Contains(e); },
                              m_particleDraws);
    } else {
        m_particleSync.Update(*m_world, step, view, mode == EditorMode::Play, m_particleDraws);
    }
    if (m_gpuDiagnostics.noParticles) {
        m_particleDraws.clear();
    }
    if (m_particleDraws.size() != m_gpuDiagnostics.emitters) {
        m_gpuDiagnostics.emitters = m_particleDraws.size();
        m_gpuDiagnostics.emittersChanged = m_gpuDiagnostics.frame;
    }
    if (m_particleDraws.empty() && !m_particlesShown) {
        return false;
    }
    m_particlesShown = !m_particleDraws.empty();
    m_renderer->SetParticleDraws(m_particleDraws);
    const bool moving = step > 0.0f && !m_particleDraws.empty();
    if (moving) {
        RequestRedraw(1); // they move: keep the viewport rendering
    }
    return moving || m_particleDraws.empty(); // also one more render when the last emitter went away
}

void EditorApp::ScanInputUsage() {
    m_context->SetInputUsage(ScanProjectInputUsage(kProjectRoot));
}

bool EditorApp::LoadProjectScene() {
    NativeFileReader files;
    const std::string path = std::string(kProjectRoot) + "/" + kProjectScene;
    const std::optional<std::string> text = files.ReadText(path);
    if (!text) {
        return false;
    }
    JsonValue json;
    std::string error;
    if (!ParseJson(*text, json, error)) {
        VT_LOG_ERROR("project: {}: {}", kProjectScene, error);
        return false;
    }
    SceneLoadResult loaded;
    m_context->ReplaceScene([&](World& world) { loaded = LoadScene(world, json, m_catalog); });
    if (!loaded.ok) {
        VT_LOG_ERROR("project: {}: {}", kProjectScene, loaded.error);
        return false;
    }
    for (const std::string& warning : loaded.warnings) {
        VT_LOG_WARN("project: {}: {}", kProjectScene, warning);
    }
    std::vector<std::string> physicsWarnings;
    m_context->ResetScenePhysics(LoadScenePhysics(json.Find("physics"), &physicsWarnings));
    for (const std::string& warning : physicsWarnings) {
        VT_LOG_WARN("project: {}: {}", kProjectScene, warning);
    }
    m_gameCode->SetPendingComponents(std::move(loaded.unknown));
    VT_LOG_INFO("project: scene loaded ({} entities)", loaded.entities.size());
    m_context->SetStatus("Project loaded");
    RequestRedraw();
    return true;
}

bool EditorApp::ProjectDirty() const {
    return m_context->Undo().Revision() != m_savedRevision || m_fileChanges != m_fileChangesSaved;
}

void EditorApp::MarkProjectSaved() {
    m_savedRevision = m_context->Undo().Revision();
    m_fileChangesSaved = m_fileChanges;
}

void EditorApp::SaveProject(SaveKind kind, std::string label, std::string replaceId) {
    if (!m_project || m_project->Saving()) {
        return;
    }
    if (m_context->Mode() != EditorMode::Edit) {
        if (kind == SaveKind::Manual) {
            m_context->SetStatus("Stop Play mode to save");
        }
        return; // saving the play state would store the simulation, not the edited scene
    }
    if (!WriteSceneFile()) {
        m_context->SetStatus("Save failed: the scene could not be written");
        return;
    }
    m_savingRevision = m_context->Undo().Revision();
    m_fileChangesSaving = m_fileChanges;
    m_project->FilesWritten(WrittenProjectFiles());
    m_project->Save(kind, std::move(label), std::move(replaceId));
    m_nextAutosave = m_now + m_autosaveSeconds;
    m_context->ProjectFilesChanged();
    RequestRedraw();
}

void EditorApp::LoadInputMapFile() {
    InputMap bindings;
    NativeFileReader files;
    if (const std::optional<std::string> text = files.ReadText(std::string(kProjectRoot) + "/" + kInputMapPath)) {
        JsonValue json;
        std::string error;
        std::vector<std::string> warnings;
        if (!ParseJson(*text, json, error) || !LoadInputMap(json, bindings, error, &warnings)) {
            VT_LOG_ERROR("project: {}: {} (no input actions)", kInputMapPath, error);
            bindings = {};
        }
        for (const std::string& warning : warnings) {
            VT_LOG_WARN("project: {}: {}", kInputMapPath, warning);
        }
    }
    m_context->ResetInputMap(std::move(bindings));
    m_inputMapWritten = m_context->InputMapRevision();
}

bool EditorApp::WriteInputMapFile() {
    namespace fs = std::filesystem;
    const std::string path = std::string(kProjectRoot) + "/" + kInputMapPath;
    std::error_code error;
    fs::create_directories(fs::path(path).parent_path(), error);
    NativeFileWriter writer;
    if (!writer.WriteText(path, WriteJson(SaveInputMap(m_context->GetInputMap())))) {
        VT_LOG_ERROR("project: cannot write {}", path);
        return false;
    }
    m_inputMapWritten = m_context->InputMapRevision();
    return true;
}

std::vector<std::string> EditorApp::WrittenProjectFiles() {
    std::vector<std::string> paths{kProjectScene};
    if (m_context->InputMapRevision() != m_inputMapWritten) {
        if (WriteInputMapFile()) {
            paths.push_back(kInputMapPath);
        } else {
            m_context->SetStatus(std::string("Could not write ") + kInputMapPath);
        }
    }
    if (m_projectGeometry) {
        std::vector<std::string> failed;
        for (std::string& path : m_projectGeometry->WriteDirty(&failed)) {
            paths.push_back(std::move(path));
        }
        for (std::string& path : m_projectAnimations->WriteDirty(&failed)) {
            paths.push_back(std::move(path));
        }
        if (!failed.empty()) {
            m_context->SetStatus("Could not write " + failed.front());
        }
    }
    return paths;
}

bool EditorApp::WriteSceneFile() {
    namespace fs = std::filesystem;
    const std::string path = std::string(kProjectRoot) + "/" + kProjectScene;
    std::error_code error;
    fs::create_directories(fs::path(path).parent_path(), error);
    JsonWriteOptions options;
    options.indent = 2;
    NativeFileWriter writer;
    JsonValue scene = SaveScene(*m_world, m_catalog, m_gameCode->PendingComponents());
    scene.Set("physics", SaveScenePhysics(m_context->GetScenePhysics()));
    if (!writer.WriteText(path, WriteJson(scene, options))) {
        VT_LOG_ERROR("project: cannot write {}", path);
        return false;
    }
    return true;
}

void EditorApp::ExportGame() {
    if (!m_project) {
        return;
    }
    if (m_context->Mode() != EditorMode::Edit) {
        m_context->SetStatus("Stop Play mode to export the game");
        return; // the play state is the simulation, not the edited scene
    }
    // The export takes the scene as it is now, saved or not.
    if (!WriteSceneFile()) {
        m_context->SetStatus("Export failed: the scene could not be written");
        return;
    }
    m_project->FilesWritten(WrittenProjectFiles());
    m_project->ExportGame();
    m_context->SetStatus("Exporting the game...");
}

void EditorApp::ApplyChangedFiles(const std::vector<std::string>& paths) {
    ++m_fileChanges;
    m_context->ProjectFilesChanged();
    bool sceneChanged = false;
    for (const std::string& path : paths) {
        sceneChanged = sceneChanged || path == kProjectScene;
    }
    m_gameCode->OnFilesChanged(kProjectRoot, paths, m_now);
    if (std::any_of(paths.begin(), paths.end(), [](const std::string& path) { return path.rfind(kGameSourceDir, 0) == 0; })) {
        ScanInputUsage(); // a source changed: the action names it uses may have
    }
    const ProjectAssetsResult assets = m_projectAssets->Update(*m_world, paths);
    if (std::find(paths.begin(), paths.end(), kInputMapPath) != paths.end()) {
        if (m_context->InputMapRevision() == m_inputMapWritten) {
            LoadInputMapFile(); // edited outside, nothing unsaved here
        } else {
            VT_LOG_WARN("project: {} changed outside the editor while the input actions have unsaved edits; saving keeps the "
                        "editor's version", kInputMapPath);
        }
    }
    const ProjectGeometryResult geometry = m_projectGeometry->Update(paths);
    if (!geometry.loaded.empty()) {
        m_context->SetStatus("Reloaded " + geometry.loaded.front() + (geometry.loaded.size() > 1 ? " and more" : ""));
    }
    const ProjectAnimationsResult clips = m_projectAnimations->Update(paths);
    if (!clips.loaded.empty()) {
        m_context->SetStatus("Reloaded " + clips.loaded.front() + (clips.loaded.size() > 1 ? " and more" : ""));
    }
    if (assets.remapped) {
        // Undo entries hold the old GPU ids of the replaced model.
        m_context->Undo().Clear();
        m_context->SetStatus("Model reloaded (undo history cleared)");
    } else if (!assets.loaded.empty()) {
        m_context->SetStatus("Imported " + assets.loaded.front() + (assets.loaded.size() > 1 ? " and more" : ""));
    }
    if (sceneChanged) {
        if (m_context->Undo().Revision() == m_savedRevision) {
            LoadProjectScene(); // edited outside (folder or code editor) and nothing to lose here
            MarkProjectSaved();
            ++m_fileChanges; // still differs from the server's save
        } else {
            VT_LOG_WARN("project: {} changed outside the editor while the scene has unsaved edits; saving keeps the "
                        "editor's version", kProjectScene);
        }
    }
}

void EditorApp::ProcessProjectEvents() {
    if (!m_project) {
        return;
    }
    const std::vector<JsonValue> events = m_projectHost.TakeEvents();
    for (const JsonValue& event : events) {
        const ProjectEffects effects = m_project->Apply(event);
        if (effects.saved) {
            if (m_projectCheck == ProjectCheck::Saving) {
                VT_LOG_INFO("editor selftest: project saved ({} entities)", m_world->EntityCount());
                m_projectCheck = ProjectCheck::None;
            }
            m_savedRevision = m_savingRevision;
            m_fileChangesSaved = m_fileChangesSaving;
            m_context->SetStatus(m_project->LastSavedKind() == SaveKind::Manual ? "Saved" : "Autosaved");
        }
        if (effects.reloadProject) {
            m_gameCode->Unload();
            m_projectAssets->ReleaseAll();
            m_projectGeometry->ReleaseAll();
            m_projectAnimations->ReleaseAll();
            m_context->Undo().Clear();
            LoadProject();
            m_context->SetStatus("Save restored");
        }
        if (!effects.changedFiles.empty()) {
            ApplyChangedFiles(effects.changedFiles);
        }
        if (effects.buildFinished) {
            ReportBuild();
        }
        if (effects.autosaveNow && ProjectDirty()) {
            SaveProject(SaveKind::Autosave, {}, {});
        }
    }
    if (!events.empty()) {
        RequestRedraw();
        KeepRedrawing();
    }
    if (m_gameCode->TakeBuildRequest(m_now)) {
        m_project->Build(); // sources changed (debounced); the server keeps at most one waiting build
    }
    // Autosave: every few minutes while there are changes (not in Play mode).
    if (m_now >= m_nextAutosave) {
        m_nextAutosave = m_now + m_autosaveSeconds;
        if (ProjectDirty() && !m_project->Saving() && m_context->Mode() == EditorMode::Edit) {
            SaveProject(SaveKind::Autosave, {}, {});
        }
    }
    m_project->SetDirty(ProjectDirty());
}

void EditorApp::ReportBuild() {
    const BuildState state = m_project->BuildStatus();
    if (m_moduleOutdated && state != BuildState::Succeeded) {
        // No new module: the stored one is better than none (the build's errors are reported below).
        VT_LOG_WARN("game: the game code could not be rebuilt; running the module built for an older engine");
        m_gameCode->LoadFromProject(kProjectRoot);
    }
    m_moduleOutdated = false;
    for (const BuildDiagnostic& d : m_project->BuildDiagnostics()) {
        const std::string where = d.line > 0 ? Format("{}:{}:{}", d.file, d.line, d.column) : d.file;
        if (d.severity == "error") {
            VT_LOG_ERROR("build: {}: {}", where, d.message);
        } else {
            VT_LOG_WARN("build: {}: {} {}", where, d.severity, d.message);
        }
    }
    if (state == BuildState::Succeeded) {
        VT_LOG_INFO("build: {}", m_project->BuildMessage().empty() ? "succeeded" : m_project->BuildMessage());
        m_context->SetStatus("Build succeeded");
    } else if (state == BuildState::Unavailable) {
        // A server without the compiler service is a valid setup (game code then comes from the SDK).
        VT_LOG_WARN("build: {}", m_project->BuildMessage());
        m_context->SetStatus("Build unavailable on this server");
    } else {
        if (m_project->BuildDiagnostics().empty() && !m_project->BuildLog().empty()) {
            // No parsed diagnostics (e.g. a rejected module): show the raw log, a bounded number of lines.
            usize start = 0;
            for (int lines = 0; start < m_project->BuildLog().size() && lines < 40; ++lines) {
                const usize end = m_project->BuildLog().find('\n', start);
                VT_LOG_ERROR("build: {}", m_project->BuildLog().substr(start, end == std::string::npos ? std::string::npos : end - start));
                start = end == std::string::npos ? m_project->BuildLog().size() : end + 1;
            }
        }
        VT_LOG_ERROR("build: {}", m_project->BuildMessage().empty() ? "failed" : m_project->BuildMessage());
        m_context->SetStatus("Build failed (see the Output Log)");
    }
}

void EditorApp::NewScene() {
    m_context->ReplaceScene([this](World& world) {
        // A minimal lit scene: a sun-like directional light, a ground plate and the game camera.
        const Entity light = world.Create();
        world.Add(light, Name{"Directional Light"});
        LocalTransform transform;
        transform.position = glm::vec3(0, 6, 0);
        transform.rotation = glm::quatLookAt(glm::normalize(glm::vec3(0.3f, -1.0f, -0.4f)), glm::vec3(0, 0, -1));
        world.Add(light, transform);
        Light directional;
        directional.type = static_cast<u32>(LightType::Directional);
        directional.intensity = 2.0f;
        directional.castShadows = true;
        world.Add(light, directional);
        const Entity ground = world.Create();
        world.Add(ground, Name{"Ground"});
        LocalTransform plate;
        plate.position = glm::vec3(0, -0.25f, 0);
        plate.scale = glm::vec3(20.0f, 0.5f, 20.0f);
        world.Add(ground, plate);
        world.Add(ground, MeshRenderer{m_demo.BoxMesh(), m_demo.DefaultMaterial(), true});
        const Entity camera = world.Create();
        world.Add(camera, Name{"Camera"});
        const glm::vec3 eye(0.0f, 5.0f, 12.0f);
        world.Add(camera, LocalTransform{eye, glm::quatLookAt(glm::normalize(-eye), glm::vec3(0, 1, 0)), glm::vec3(1.0f)});
        world.Add(camera, Camera{});
    });
    m_context->SetStatus("New scene");
    RequestRedraw();
}

std::string EditorApp::LossContext() const {
    std::string text = "Editor: ";
    if (m_context) {
        const EditorMode mode = m_context->Mode();
        text += mode == EditorMode::Play ? "Play" : mode == EditorMode::Paused ? "Pause" : "Edit";
        text += " mode";
    }
    if (m_world) {
        text += ", " + std::to_string(m_world->EntityCount()) + " entities, " +
                std::to_string(m_world->Select<const Light>().Count()) + " lights, " +
                std::to_string(m_world->Select<const ParticleEmitter>().Count()) + " particle emitters";
    }
    text += ", window " + std::to_string(m_width) + "x" + std::to_string(m_height) + ".";
    // How many frames before the loss the GPU data last changed (a change that the loss follows at once points
    // to the part that handles it).
    const GpuDiagnostics& d = m_gpuDiagnostics;
    const auto ago = [&](u64 at) { return at == 0 ? std::string("never") : std::to_string(d.frame - at) + " frames ago"; };
    text += " Last changes: drawn meshes " + ago(d.renderablesChanged) + ", lights " + ago(d.lightsChanged) +
            ", particle emitters " + ago(d.emittersChanged) + " (" + std::to_string(d.emitters) + " drawn).";
    char load[160];
    std::snprintf(load, sizeof(load), " GPU load protection: %s, level '%s', slowest submission %.0f ms, %llu slow.",
                  m_gpuLoad.Enabled() ? "on" : "off", GpuLoadLevelName(m_gpuLoad.Level()), m_gpuLoad.MaxSeconds() * 1000.0,
                  static_cast<unsigned long long>(m_gpuLoad.SlowCount()));
    text += load;
    if (m_resources) {
        text += std::string(" GPU submissions before the loss (oldest first, '|' ends a frame): ") +
                m_resources->DescribeRecentSubmissions() + ".";
    }
    text += d.options.empty() ? " Diagnostics: ?gpu=noparticles, nolights, noshadows or noocclusion in the URL turns that part off."
                              : " Diagnostics: ?gpu=" + d.options + ".";
    if (const std::string page = PageLossContext(); !page.empty()) {
        text += " " + page;
    }
    return text;
}

bool EditorApp::Frame(const FrameInfo& frame) {
    switch (m_gpu.State()) {
    case GpuState::Ready:
        break;
    case GpuState::Failed:
    case GpuState::Lost:
        if (!m_failureReported) {
            m_failureReported = true;
            if (m_gpu.State() == GpuState::Lost) {
                // What the editor was doing, for a report (the console keeps it after a reload too).
                const std::string context = LossContext();
                VT_LOG_ERROR("GPU device lost: {} ({})", m_gpu.LostReason(), context);
                ShowPageError(GpuLostMessage(m_gpu.LostReason()) + "\n" + context);
            } else {
                ShowPageError(m_gpu.FailureReason());
            }
        }
        return true;
    default:
        return true;
    }
    if (!m_gpu.FirstError().empty()) {
        if (!m_failureReported) {
            m_failureReported = true;
            ShowPageError("WebGPU error: " + m_gpu.FirstError());
        }
        return true;
    }
    if (!m_resources && !CreateEditor()) {
        ShowPageError("Failed to create the editor (see the browser console for shader errors).");
        return false;
    }

    // Project events and autosave run even when no frame is drawn.
    m_now = frame.timeSeconds;
    ProcessProjectEvents();
    if (m_gameCode->Poll()) { // a game module finished compiling in the background
        RequestRedraw();
    }

    // Lazy redraw: build a frame only when something may have changed.
    const bool continuous = m_shell->WantsContinuousRedraw() || m_viewport->Busy() || m_selfTest != nullptr;
    if (!continuous && m_redrawFrames == 0 && m_now >= m_redrawUntil) {
        m_resources->CollectGarbage();
        return true;
    }
    if (m_redrawFrames > 0) {
        --m_redrawFrames;
    }

    // Gameplay (Play mode), then the scene upload.
    // The simulation exists while the game runs; it is made before the game code's Start systems, so they
    // can already query it.
    if (m_context->Mode() != EditorMode::Edit && !m_physics) {
        CreatePhysics();
    }
    if (m_context->Mode() == EditorMode::Play) {
        // The game UI from the pointer over the viewport, before the game code (it reads `clicked`, `changed`).
        const glm::vec2 screen(static_cast<f32>(m_viewport->Width()), static_cast<f32>(m_viewport->Height()));
        UpdateUiInput(*m_world, LayoutUi(*m_world, screen, VisibilityView::Game), m_context->GameUiPointer(), m_uiInput);
        m_context->GameUiPointer().ClearEdges(); // the next frame sees only the events after this one
    } else if (m_context->Mode() == EditorMode::Edit) {
        m_uiInput = {};
        m_context->GameUiPointer() = {};
    }
    m_gameCode->Tick(frame.deltaSeconds);
    if (m_gameCode->TakeSceneResetRequest() && m_context->Mode() != EditorMode::Edit) {
        ResetPlay();
    }
    // The world systems (spin, path followers, animation, physics) run at the game code's time scale.
    m_context->Tick(frame.deltaSeconds * m_gameCode->TimeScale());
    if (m_context->Mode() == EditorMode::Edit && m_physics) {
        m_gameCode->SetPhysics(nullptr);
        m_physics.reset(); // Stop: the next Play starts from the restored scene
    }
    m_sweeps->Update(*m_world, m_geometry); // sweep meshes follow their curves and settings
    // Edit mode hides what the Outliner's eye hides; Play and Pause show the scene as the game does.
    const VisibilityView view = m_context->Mode() == EditorMode::Edit ? VisibilityView::Editor : VisibilityView::Game;
    m_sync->SetVisibilityView(view);
    const SceneSyncStats stats = m_sync->Sync();
    // GPU load protection: lighter rendering after slow GPU submissions, and no new work while earlier frames
    // are still queued (the frame is then skipped after the UI, see below).
    const bool gpuMaySubmit = UpdateGpuLoad(m_gpuLoad, *m_resources);
    m_lights->SetDirectionalOnly(m_gpuDiagnostics.noLights || !m_gpuLoad.LocalLightsAllowed());
    m_lights->SetShadowsEnabled(!m_gpuDiagnostics.noShadows && m_gpuLoad.ShadowsAllowed());
    m_renderer->SetParticleFraction(m_gpuDiagnostics.noParticles ? 0.0f : m_gpuLoad.ParticleFraction());
    const bool lightsChanged = m_lights->Sync(*m_sync);
    ++m_gpuDiagnostics.frame;
    if (lightsChanged) {
        m_gpuDiagnostics.lightsChanged = m_gpuDiagnostics.frame;
    }
    if (m_sync->RenderablesChanged()) {
        m_gpuDiagnostics.renderablesChanged = m_gpuDiagnostics.frame;
    }
    const bool sceneChanged = stats.changedSlots > 0 || stats.hierarchyChanged;
    if (sceneChanged) {
        m_context->MarkSceneChanged();
    }
    // The game view follows the scene's camera (only looked up while playing or paused).
    m_context->SetGameCamera(m_context->Mode() != EditorMode::Edit ? FindActiveCameraPose(*m_world) : std::nullopt);

    // UI. A new interface size or pixel ratio (another monitor) re-applies the theme between frames; the
    // fonts are rasterized at the new size on demand.
    if (const f32 scale = std::clamp(platform::DevicePixelRatio(), 1.0f, 3.0f) * m_context->UiScale().Value();
        std::abs(scale - m_appliedScale) > 1e-3f) {
        m_appliedScale = scale;
        EditorTheme::Apply(scale);
        RequestRedraw();
    }
    m_platform.NewFrame(frame.deltaSeconds);
    ImGui_ImplWGPU_NewFrame();
    ImGui::NewFrame();
    m_shell->SetDeviceStatus("WebGPU · " + std::to_string(m_gpu.Width()) + "×" + std::to_string(m_gpu.Height()), true);
    m_shell->Draw();
    m_context->DropPlaySelection(); // e.g. an entity created from a menu while playing
    if (m_selfTest && !m_selfTest->Step(*m_context)) {
        m_selfTest.reset();
    }
    ImGui::Render();
    m_platform.UpdateCursor();
    m_platform.PublishSelection();
    m_shell->SaveLayoutIfNeeded();

    // GPU: the viewport image (if anything changed), then the UI into the surface.
    if (!gpuMaySubmit) {
        RequestRedraw(1); // the GPU is still busy with earlier frames
        return true;
    }
    const wgpu::Texture target = m_gpu.AcquireSurfaceTexture();
    if (!target) {
        RequestRedraw(1);
        return true;
    }
    // Curves and surfaces: new or edited ones are evaluated in the next scene render; the line list is
    // collected after the UI so that this frame's edits show (the editor shows every curve except in the
    // game view, which shows what the game shows).
    m_renderer->Geometry().Sync(m_geometry);
    const bool geometryChanged = m_geometry.Revision() != m_geometryRevision;
    m_geometryRevision = m_geometry.Revision();
    std::vector<CurveDraw> curveDraws;
    CollectCurveDraws(*m_world, m_context->GameViewActive(), curveDraws, view);
    const bool curvesChanged = curveDraws != m_curveDraws;
    if (curvesChanged) {
        m_curveDraws = std::move(curveDraws);
        m_renderer->SetCurveDraws(m_curveDraws);
    }
    const bool particlesActive = UpdateParticles(view, frame.deltaSeconds);

    // The game UI: always in Play mode, in Edit mode while View > Game UI is on. Only the game view lets the UI
    // occlude the scene (the editor's own camera sees the scene behind it).
    UiDrawList uiDraws;
    if (m_context->Mode() != EditorMode::Edit || m_context->ShowGameUi()) {
        const glm::vec2 screen(static_cast<f32>(m_viewport->Width()), static_cast<f32>(m_viewport->Height()));
        BuildUiDraws(*m_world, LayoutUi(*m_world, screen, view), screen, &m_uiFont, uiDraws);
    }
    const bool uiOccluding = m_context->GameViewActive();
    const bool uiChanged = !(uiDraws == m_uiDraws) || uiOccluding != m_uiOccluding;
    if (uiChanged) {
        m_uiDraws = std::move(uiDraws);
        m_uiOccluding = uiOccluding;
        m_renderer->SetUiDraws(m_uiDraws, m_uiOccluding);
    }

    wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    ViewportFrame viewportFrame;
    viewportFrame.seconds = static_cast<f32>(frame.timeSeconds);
    viewportFrame.delta = frame.deltaSeconds;
    viewportFrame.sceneChanged = sceneChanged || geometryChanged || curvesChanged || uiChanged || particlesActive;
    viewportFrame.lightsChanged = lightsChanged;
    if (m_viewport->Render(encoder, *m_context, viewportFrame)) {
        RequestRedraw(2); // the UI shows the new image next frame; statistics follow
    }
    wgpu::RenderPassColorAttachment color;
    color.view = target.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {0.043, 0.051, 0.071, 1.0};
    wgpu::RenderPassDescriptor pass;
    pass.label = "editor ui";
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    const wgpu::RenderPassEncoder ui = encoder.BeginRenderPass(&pass);
    ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), ui.Get());
    ui.End();
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1, "editor: tone map, overlays, UI", true);
    m_viewport->AfterSubmit();
    m_viewport->EndFrame();
    RenderCameraPreview(viewportFrame);
    m_gpu.Present();
    m_resources->CollectGarbage();
    ++m_drawnFrames;

    if (!m_loggedReady && m_drawnFrames >= 3 && m_viewport->HasImage()) {
        m_loggedReady = true;
        VT_LOG_INFO("editor: ready ({} entities, {} panels, {} renderables)", m_world->EntityCount(),
                    m_panels.Entries().size(), m_renderer->RenderableCount());
        vt_editor_ready();
    }
    if (m_loggedReady && m_projectCheck == ProjectCheck::Save) {
        // An undoable edit, then a manual save through the whole chain (scene file, bridge, server).
        m_context->CreateEmpty("Persisted check", kNullEntity, glm::vec3(1.0f, 2.0f, 3.0f));
        SaveProject(SaveKind::Manual, "selftest", {});
        m_projectCheck = ProjectCheck::Saving;
    } else if (m_loggedReady && m_projectCheck == ProjectCheck::Load) {
        bool found = false;
        m_world->Select<const Name, const LocalTransform>().Each([&](const Name& name, const LocalTransform& transform) {
            found = found || (name.value.View() == "Persisted check" && transform.position == glm::vec3(1.0f, 2.0f, 3.0f));
        });
        if (found && !ProjectDirty()) {
            VT_LOG_INFO("editor selftest: project restored ({} entities)", m_world->EntityCount());
        } else {
            VT_LOG_ERROR("editor selftest: the saved entity is missing after reload (found {}, dirty {})", found, ProjectDirty());
        }
        m_projectCheck = ProjectCheck::None;
    } else if (m_loggedReady && m_projectCheck == ProjectCheck::GameCode) {
        RunGameCodeCheck();
    } else if (m_projectCheck == ProjectCheck::GameCodePlaying) {
        RequestRedraw();
        if (++m_gameCheckFrames >= 30) {
            const LocalTransform* transform = m_world->GetConst<LocalTransform>(m_gameCheckEntity);
            const f32 y = transform != nullptr ? transform->position.y : 0.0f;
            if (transform != nullptr && std::abs(y) > 1e-4f && !m_gameCode->Game().Failed()) {
                const ScriptHost::ParallelStats parallel = m_gameCode->Game().Host().Parallel();
                VT_LOG_INFO("editor selftest: game code ran (y = {} after {} frames; {} parallel chunks, {} on workers)",
                            y, m_gameCheckFrames, parallel.chunks, parallel.chunksOnWorkers);
            } else {
                VT_LOG_ERROR("editor selftest: the game code did not move the entity (y = {}, failed {})", y, m_gameCode->Game().Failed());
            }
            m_context->Stop();
            m_projectCheck = ProjectCheck::None;
        }
    }
    return true;
}

void EditorApp::RunGameCodeCheck() {
    const BuildState build = m_project->BuildStatus();
    if (build == BuildState::Failed || build == BuildState::Unavailable) {
        VT_LOG_ERROR("editor selftest: the game code build did not succeed: {}", m_project->BuildMessage());
        m_projectCheck = ProjectCheck::None;
        return;
    }
    RequestRedraw(); // keep the frames coming while the build runs
    if (!m_gameCode->Loaded()) {
        return;
    }
    const std::optional<ComponentId> bob = m_world->Registry().FindByName("Bob");
    if (!bob) {
        VT_LOG_ERROR("editor selftest: the starter code's Bob component is not registered");
        m_projectCheck = ProjectCheck::None;
        return;
    }
    m_gameCheckEntity = m_context->CreateEmpty("Bob check", kNullEntity, glm::vec3(0.0f));
    void* slot = m_world->AddRaw(m_gameCheckEntity, *bob);
    m_world->Registry().Info(*bob).Construct(slot);
    VT_LOG_INFO("editor selftest: game code loaded ({}), playing", m_gameCode->StatusText());
    m_context->Play();
    m_gameCheckFrames = 0;
    m_projectCheck = ProjectCheck::GameCodePlaying;
}

void EditorApp::OnEvent(const Event& event) {
    // The Input panel waits for a key: the next key press is the binding (Escape cancels), not UI input.
    if (const auto* key = std::get_if<KeyEvent>(&event); key != nullptr && m_context && m_context->CapturingKey()) {
        if (key->pressed && !key->repeat) {
            if (key->keyCode == 27) {
                m_context->SetCapturingKey(false);
            } else {
                m_context->CaptureKey(key->keyCode);
            }
        }
        RequestRedraw();
        return;
    }
    std::visit(
        [this](const auto& e) {
            using T = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<T, ResizeEvent>) {
                m_width = std::max(e.width, 1u);
                m_height = std::max(e.height, 1u);
                m_gpu.Resize(m_width, m_height);
            } else if constexpr (std::is_same_v<T, KeyEvent>) {
                // Shift+Esc: the game lets go of the input (while the pointer is locked the browser keeps Escape:
                // GameCodeController releases on the lost lock when Shift is down).
                const bool release = e.pressed && e.shift && e.keyCode == 27;
                if (release && m_gameCode && m_gameCode->ReleaseInput()) {
                    return;
                }
                if (m_gameCode && (!m_context || !m_context->Blocked()) && (!m_imguiReady || !ImGui::GetIO().WantTextInput)) {
                    m_gameCode->OnKey(e.keyCode, e.pressed); // used only while playing
                }
            } else if constexpr (std::is_same_v<T, MouseMoveEvent>) {
                // The game's mouse straight from the events (not from the UI frame): the position, and the
                // movement over the viewport, or anywhere while the pointer is locked.
                if (m_gameCode && m_context) {
                    m_gameCode->OnMouseMove(glm::vec2(e.x, e.y));
                    if (m_context->Mode() == EditorMode::Play && m_context->GetGameMouse().focused &&
                        (m_context->GetGameMouse().inside || platform::IsPointerLocked())) {
                        m_context->GetGameMouse().delta += glm::vec2(e.deltaX, e.deltaY);
                    }
                }
            } else if constexpr (std::is_same_v<T, MouseButtonEvent>) {
                if (m_gameCode && m_context && e.button != MouseButton::Other) {
                    const u32 button = e.button == MouseButton::Left ? 0u : e.button == MouseButton::Right ? 1u : 2u;
                    m_gameCode->OnMouseButton(button, e.pressed, glm::vec2(e.x, e.y));
                }
            } else if constexpr (std::is_same_v<T, MouseWheelEvent>) {
                if (m_gameCode && m_context) {
                    m_gameCode->OnMouseWheel(e.deltaY); // positive down, as the game reads it
                }
            } else if constexpr (std::is_same_v<T, FocusEvent>) {
                if (m_gameCode && !e.focused) {
                    m_gameCode->ReleaseKeys();
                }
            }
        },
        event);
    if (m_imguiReady) {
        m_platform.OnEvent(event);
    }
    RequestRedraw();
    KeepRedrawing();
}

void EditorApp::Shutdown() {
    if (m_imguiReady) {
        m_shell.reset();
        m_panels.Clear();
        ImGui_ImplWGPU_Shutdown();
        m_platform.Shutdown();
        ImGui::DestroyContext();
        m_imguiReady = false;
    }
    m_selfTest.reset();
    m_projectUi.reset();
    if (m_projectAssets) {
        m_projectAssets->ReleaseAll();
        m_projectAssets.reset();
    }
    if (m_projectGeometry) {
        m_projectGeometry->ReleaseAll();
        m_projectGeometry.reset();
    }
    m_geometry.Clear();
    if (m_projectAnimations) {
        m_projectAnimations->ReleaseAll();
        m_projectAnimations.reset();
    }
    m_animations.Clear();
    m_project.reset();
    m_gameCode.reset(); // before the world and context it acts on
    m_context.reset();
    if (m_geometryEditor) {
        m_geometryEditor->SetProject(nullptr);
    }
    m_geometryEditor.reset();
    if (m_animationEditor) {
        m_animationEditor->SetProject(nullptr);
    }
    m_animationEditor.reset();
    m_sweeps.reset(); // releases the sweep meshes while the mesh pool is alive
    if (m_context) {
        m_context->SetCameraPreview(nullptr);
        m_context->SetGpuLoad(nullptr);
    }
    m_cameraPreview.reset();
    m_viewport.reset();
    m_brandView = nullptr;
    if (m_brandTexture) {
        m_resources->Retire(std::move(m_brandTexture));
    }
    if (m_uploader) {
        for (AssetCatalog::Model& model : m_catalog.Models()) {
            m_uploader->Release(model.model);
        }
        m_catalog.Clear();
        m_uploader.reset();
    }
    m_renderer.reset();
    m_shaders.reset();
    m_resources.reset();
    m_lights.reset();
    m_sync.reset();
    m_world.reset();
    m_gpu.Shutdown();
}


void EditorApp::RenderCameraPreview(const ViewportFrame& frame) {
    // After the main submit (the scene renderer's state of this frame is reused in order), at the viewport's
    // size. The preview shows what the game would show: its curves and its UI over the scene.
    const u32 width = m_viewport->Width();
    const u32 height = m_viewport->Height();
    if (!m_cameraPreview->Prepare(*m_world, width, height, frame.sceneChanged || frame.lightsChanged,
                                  m_context->Mode() == EditorMode::Play, m_context->DebugMode())) {
        return;
    }
    const VisibilityView view = m_context->Mode() == EditorMode::Edit ? VisibilityView::Editor : VisibilityView::Game;
    std::vector<CurveDraw> gameCurves;
    CollectCurveDraws(*m_world, true, gameCurves, view);
    const glm::vec2 screen(static_cast<f32>(width), static_cast<f32>(height));
    UiDrawList gameUi;
    BuildUiDraws(*m_world, LayoutUi(*m_world, screen, VisibilityView::Game), screen, &m_uiFont, gameUi);
    m_renderer->SetCurveDraws(gameCurves);
    m_renderer->SetUiDraws(gameUi, true);
    wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    m_cameraPreview->Render(encoder, frame.seconds, frame.delta);
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1, "camera preview: tone map");
    // Back to the viewport's lists for the next viewport render.
    m_renderer->SetCurveDraws(m_curveDraws);
    m_renderer->SetUiDraws(m_uiDraws, m_uiOccluding);
    RequestRedraw(2); // the panel shows the new image next frame
}
} // namespace vt::editor

#if VT_PLATFORM_WEB
// Called by the project bridge (server/client/editor/bridge.ts) on visibilitychange/beforeunload.
extern "C" EMSCRIPTEN_KEEPALIVE int vt_editor_autosave_now() {
    return vt::editor::g_editorApp != nullptr && vt::editor::g_editorApp->AutosaveNow() ? 1 : 0;
}
#endif
