#pragma once

// The web editor application: GPU context, scene renderer, ImGui (imgui_impl_wgpu + ImGuiPlatform), the
// editor shell and panels, and lazy redraw (Architecture 12.6): a frame is built only after input, while
// something is animating (Play mode, camera flight, live panels) or while a GPU answer is outstanding.
// Without changes the canvas is left alone and the browser keeps showing the last image.

#include <memory>

#include <webgpu/webgpu_cpp.h>

#include "physics/PhysicsScene.h"
#include "project/ProjectAnimations.h"
#include "project/ProjectAssets.h"
#include "project/ProjectGeometry.h"
#include "scene/CurveDraws.h"
#include "scene/PathFollowing.h"
#include "scene/SweepSync.h"
#include "ui/UiFont.h"
#include "ui/UiSystem.h"
#include "app/CameraPreviewRenderer.h"
#include "app/ViewportRenderer.h"
#include "app/WebProjectHost.h"
#include "asset/AssetCatalog.h"
#include "core/EditorContext.h"
#include "core/EditorShell.h"
#include "core/GameCodeController.h"
#include "core/ImGuiPlatform.h"
#include "core/LogCapture.h"
#include "core/PanelRegistry.h"
#include "core/ProjectSession.h"
#include "core/ProjectUi.h"
#include "demo/DemoScene.h"
#include "ecs/ComponentRegistry.h"
#include "ecs/World.h"
#include "gpu/GpuContext.h"
#include "gpu/GpuResources.h"
#include "gpu/ModelUploader.h"
#include "gpu/SceneRenderer.h"
#include "gpu/ShaderCompiler.h"
#include "platform/Application.h"
#include "render/GpuLoadGovernor.h"
#include "render/MaterialTable.h"
#include "render/ShadingModel.h"
#include "scene/LightSync.h"
#include "scene/SceneSync.h"
#include "shader/EmbeddedShaders.h"

namespace vt::editor {

class EditorSelfTest;

class EditorApp final : public IApplication {
public:
    EditorApp();
    ~EditorApp() override;

    bool Init(u32 width, u32 height) override;
    bool Frame(const FrameInfo& frame) override;
    // One line for the GPU device lost message: mode, scene size, the page's pointer lock request.
    std::string LossContext() const;
    void OnEvent(const Event& event) override;
    void Shutdown() override;
    bool CapturesKeyboard() const override { return m_imguiReady; }

private:
    bool CreateEditor();
    void CreateBrandTexture();
    void LoadDemoScene();
    void NewScene();

    // ---- Server project (Architecture 12.2-12.5) ----
    void OpenProject(const BridgeInfo& info);
    // Loads the project's models and its scene (the demo scene for a new project).
    void LoadProject();
    // Writes the scene into the working copy (save, export).
    bool WriteSceneFile();
    // Writes the changed curve and surface files; returns them with the scene file (for files_written).
    std::vector<std::string> WrittenProjectFiles();
    void ExportGame();
    bool LoadProjectScene();
    void ProcessProjectEvents();
    // The project's input bindings (settings/input.vtinput).
    void LoadInputMapFile();
    void ScanInputUsage(); // where src/ uses the input actions (the Input panel)
    // Particle emitters of this frame for the renderer; true if the viewport must render (they moved).
    bool UpdateParticles(VisibilityView view, f32 delta);
    // The simulation for Play (made before the game code's Start systems so they can query it).
    void CreatePhysics();
    // The game code's ResetScene: restores the scene captured on Play and restarts the game.
    void ResetPlay();
    // File > Load demo > Spire or a GPU test variant of it (confirmed in the shell): the sample game's files into
    // the open project.
    void LoadSpire(SpireVariant variant);
    bool WriteInputMapFile();
    // The Camera Preview panel's image, in its own submit after the frame's main one.
    void RenderCameraPreview(const ViewportFrame& frame);
    // Writes a finished build's diagnostics into the log.
    void ReportBuild();
    void RunGameCodeCheck();
    void SaveProject(SaveKind kind, std::string label, std::string replaceId);
    void ApplyChangedFiles(const std::vector<std::string>& paths);
    bool ProjectDirty() const;
    void MarkProjectSaved();

public:
    // Starts an autosave now if there are changes (the page calls it when the tab is hidden or closed, when
    // no frames run). Returns true if a save started.
    bool AutosaveNow();

private:
    void RequestRedraw(u32 frames = 3) { m_redrawFrames = std::max(m_redrawFrames, frames); }
    // After input the UI keeps redrawing for a short while: ImGui animates with time (modal background
    // fade, tooltip delay, blinking), which would otherwise stall until the next input.
    void KeepRedrawing() { m_redrawUntil = m_now + kInputRedrawSeconds; }
    static constexpr f64 kInputRedrawSeconds = 0.75;

    GpuContext m_gpu;
    ComponentRegistry m_registry;
    std::unique_ptr<World> m_world;
    std::unique_ptr<SceneSync> m_sync;
    std::unique_ptr<LightSync> m_lights;
    MaterialTable m_materials;
    BlinnPhongShadingModel m_shadingModel;
    AssetCatalog m_catalog;
    GeometryLibrary m_geometry; // curves and surfaces (demo and project)
    AnimationLibrary m_animations; // animation clips (project, or made in memory)
    std::unique_ptr<SweepSync> m_sweeps;
    std::unique_ptr<PhysicsScene> m_physics; // exists while playing (made on the first Play frame)
    u64 m_physicsRevision = 0;               // the scene physics settings it was given
    u64 m_inputMapWritten = 0;               // the input map revision last read or written
    u64 m_geometryRevision = ~0ull;
    std::vector<CurveDraw> m_curveDraws;
    ParticleSync m_particleSync;
    std::vector<ParticleEmitterDraw> m_particleDraws;
    EditorMode m_particleMode = EditorMode::Edit;
    bool m_particlesShown = false;
    // GPU diagnostics: ?gpu=noparticles,nolights,noshadows,noocclusion turns parts of the rendering off, and the
    // device lost message says how many frames before it the scene's GPU data last changed.
    struct GpuDiagnostics {
        bool noParticles = false;
        bool noLights = false; // point and spot lights
        bool noShadows = false;
        bool noOcclusion = false;
        std::string options;   // as given in the URL
        u64 frame = 0;
        u64 lightsChanged = 0;
        u64 renderablesChanged = 0;
        u64 emittersChanged = 0;
        usize emitters = 0;
    } m_gpuDiagnostics;
    // GPU load protection (render/GpuLoadGovernor.h; ?gpu=noprotection turns it off, ?gpu=adaptive starts the
    // adaptive particle budget; both also in the GPU Monitor panel).
    GpuLoadGovernor m_gpuLoad;
    UiFont m_uiFont;           // the game UI's font
    UiInputState m_uiInput;    // game UI state between Play frames
    UiDrawList m_uiDraws;      // as last handed to the renderer
    bool m_uiOccluding = false;
    DemoScene m_demo;

    EngineShaderSource m_shaderSource;
    std::unique_ptr<GpuResources> m_resources;
    std::unique_ptr<ShaderCompiler> m_shaders;
    std::unique_ptr<SceneRenderer> m_renderer;
    std::unique_ptr<ModelUploader> m_uploader;
    std::unique_ptr<ViewportRenderer> m_viewport;
    std::unique_ptr<CameraPreviewRenderer> m_cameraPreview;

    std::shared_ptr<LogBuffer> m_log;
    std::unique_ptr<GeometryEditor> m_geometryEditor; // outlives the context (its undo commands refer to it)
    std::unique_ptr<AnimationEditor> m_animationEditor; // likewise
    std::unique_ptr<EditorContext> m_context;
    PanelRegistry m_panels;
    std::unique_ptr<EditorShell> m_shell;
    ImGuiPlatform m_platform;
    std::unique_ptr<EditorSelfTest> m_selfTest;
    WebProjectHost m_projectHost;
    std::unique_ptr<ProjectSession> m_project;
    std::unique_ptr<ProjectUi> m_projectUi;
    std::unique_ptr<ProjectAssets> m_projectAssets;
    std::unique_ptr<ProjectGeometry> m_projectGeometry;
    std::unique_ptr<ProjectAnimations> m_projectAnimations;
    std::unique_ptr<GameCodeController> m_gameCode; // the project's game module (Play, hot reload, builds)
    u64 m_savedRevision = 0;      // undo revision at the last save (or load)
    u64 m_savingRevision = 0;     // undo revision the running save captured
    u64 m_fileChanges = 0;        // working-copy changes outside the scene (uploads, folder, code editor)
    u64 m_fileChangesSaved = 0;
    u64 m_fileChangesSaving = 0;
    f32 m_appliedScale = 1.0f; // device pixel ratio x interface size, as the theme was last applied
    f64 m_nextAutosave = 0.0;
    u32 m_autosaveSeconds = 120;
    std::string m_engineVersion; // the engine this page runs (from the bridge)
    // The project's stored module was built for another engine: it waits for the rebuild that the project
    // load started, and is loaded as it is only if that build cannot produce a module.
    bool m_moduleOutdated = false;
    // CI check of the save/load chain (?selftest=project-save, then ?selftest=project-load in a new page).
    // ?selftest=game-code on a new project: starter code -> server build -> module -> Play moves an entity.
    enum class ProjectCheck : u8 { None, Save, Saving, Load, GameCode, GameCodePlaying };
    ProjectCheck m_projectCheck = ProjectCheck::None;
    Entity m_gameCheckEntity;
    u32 m_gameCheckFrames = 0;
    wgpu::Texture m_brandTexture;
    wgpu::TextureView m_brandView;

    u32 m_width = 1;
    u32 m_height = 1;
    u32 m_redrawFrames = 3;
    f64 m_now = 0.0;
    f64 m_redrawUntil = 0.0;
    bool m_imguiReady = false;
    bool m_failureReported = false;
    bool m_loggedReady = false;
    u64 m_drawnFrames = 0;
};

} // namespace vt::editor
