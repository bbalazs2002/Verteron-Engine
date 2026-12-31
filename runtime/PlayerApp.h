#pragma once

// The Verteron player (Architecture 18): runs an exported game, or the engine demo when the page names no
// game package.
//
// Game: the page's shell downloads game.pak into /game.pak before main(); the player unpacks it into
// /project, reads project.json, imports the project's models (ProjectAssets), loads the game module with
// the same loader as the editor (GameCode: background compilation, every worker thread), then loads the
// scene and plays it from its active Camera, with the keyboard handed to the game.
//
// Demo (M2): an animated scene hierarchy (orbiting pivots, planets, moons) with a fixed time step, so that a
// given frame always looks the same (CI screenshots). Debug views from the URL (?debug=...).

#include <memory>
#include <optional>
#include <string>

#include <webgpu/webgpu_cpp.h>

#include "core/jobs/JobSystem.h"
#include "demo/DemoScene.h"
#include "physics/PhysicsScene.h"
#include "ecs/ComponentRegistry.h"
#include "ecs/EntitySnapshot.h"
#include "ecs/World.h"
#include "gpu/GpuContext.h"
#include "gpu/GpuResources.h"
#include "gpu/ModelUploader.h"
#include "gpu/SceneRenderer.h"
#include "gpu/ShaderCompiler.h"
#include "module/ModuleLoader.h"
#include "platform/Application.h"
#include "project/GameManifest.h"
#include "project/ProjectAssets.h"
#include "project/ProjectAnimations.h"
#include "ui/UiFont.h"
#include "ui/UiSystem.h"
#include "project/ProjectGeometry.h"
#include "scene/CurveDraws.h"
#include "scene/PathFollowing.h"
#include "scene/SweepSync.h"
#include "render/MaterialTable.h"
#include "render/ShadingModel.h"
#include "scene/LightSync.h"
#include "scene/SceneSync.h"
#include "script/GameCode.h"
#include "shader/EmbeddedShaders.h"

namespace vt {

inline constexpr const char* kPlayerPackagePath = "/game.pak";
inline constexpr const char* kPlayerProjectRoot = "/project";

class PlayerApp final : public IApplication {
public:
    bool Init(u32 width, u32 height) override;
    bool Frame(const FrameInfo& frame) override;
    void OnEvent(const Event& event) override;
    void Shutdown() override;

private:
    enum class Stage : u8 { Starting, LoadingCode, Playing, Failed };

    // Unpacks /game.pak (if the shell provided one) and reads its manifest. False on a broken package.
    bool OpenPackage();
    bool CreateRenderer();
    // Game: imports the models and starts loading the module. Demo: builds the demo entities.
    bool StartContent();
    // Game: the module is ready (or there is none): load the scene and begin play.
    bool StartGame();
    void Fail(const std::string& message);
    void RenderFrame(const FrameInfo& frame, f32 delta);
    void ResetScene();

    GpuContext m_gpu;
    ComponentRegistry m_registry;
    std::unique_ptr<World> m_world;
    std::unique_ptr<SceneSync> m_sync;
    std::unique_ptr<LightSync> m_lightSync;
    MaterialTable m_materials;
    BlinnPhongShadingModel m_shadingModel;

    EngineShaderSource m_shaderSource;
    std::unique_ptr<GpuResources> m_resources;
    std::unique_ptr<ShaderCompiler> m_shaders;
    std::unique_ptr<SceneRenderer> m_renderer;
    std::unique_ptr<ModelUploader> m_uploader;
    std::unique_ptr<ProjectAssets> m_projectAssets;
    std::unique_ptr<ProjectGeometry> m_projectGeometry;
    GeometryLibrary m_geometry;
    std::unique_ptr<ProjectAnimations> m_projectAnimations;
    AnimationLibrary m_animations;
    std::unique_ptr<SweepSync> m_sweeps;
    std::unique_ptr<PhysicsScene> m_physics;
    ScenePhysics m_scenePhysics; // the scene file's gravity and global forces
    EntitySnapshot m_startSnapshot; // the scene when the game started (ResetScene)
    InputMap m_inputMap; // settings/input.vtinput of the package (empty: no input action fires)
    std::vector<CurveDraw> m_curveDraws;
    ParticleSync m_particleSync;
    std::vector<ParticleEmitterDraw> m_particleDraws;
    UiFont m_uiFont;
    UiPointer m_uiPointer;
    UiInputState m_uiInput;
    bool m_uiPressUnseen = false;  // a press the UI has not run with yet
    bool m_uiReleasePending = false; // its release, held back for one UI update (fast clicks)
    UiDrawList m_uiDraws;
    AssetCatalog m_catalog;
    DemoScene m_demo;

    // Game code: the job system outlives the loader, the loader outlives the game code.
    std::unique_ptr<JobSystem> m_jobs;
    std::unique_ptr<ModuleLoader> m_loader;
    std::unique_ptr<GameCode> m_game;

    std::optional<GameManifest> m_manifest; // set: a game; empty: the demo
    Stage m_stage = Stage::Starting;
    RenderDebugMode m_debugMode = RenderDebugMode::None;
    f64 m_lastTime = -1.0;
    u32 m_frameIndex = 0;
    bool m_failureReported = false;
    bool m_loggedScene = false;
    bool m_loggedVisible = false;
    bool m_warnedNoCamera = false;
};

} // namespace vt
