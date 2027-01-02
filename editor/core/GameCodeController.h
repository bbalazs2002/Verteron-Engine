#pragma once

// The game code of the open project in the editor (Architecture 11.3–11.5):
// - loads the project's built module (build/game.wasm in the working copy) before the scene, and again
//   whenever a build or the local folder replaces it (hot reload with state transfer, GameCode);
// - runs its systems in Play mode (Start when Play begins) and hands it the keyboard;
// - asks for a build when sources under src/ change (debounced), and reports build results in the log;
// - keeps scene components of types the module does not (yet) register, so saving never loses them.
// A hot reload in Play mode stops Play first: the snapshot taken at Play holds component ids that the
// reload changes. Undo history is cleared after a reload for the same reason.
// Modules compile in the background (Poll swaps them in when ready) and run on a small job system as well,
// so that game code can use parallel queries.

#include <memory>
#include <string>
#include <vector>

#include "core/EditorContext.h"
#include "core/jobs/JobSystem.h"
#include "module/ModuleLoader.h"
#include "scene/SceneSerializer.h"
#include "script/GameCode.h"

namespace vt::editor {

inline constexpr const char* kGameModulePath = "build/game.wasm";
// The engine version the module was built for (one line), written next to it by every server build.
inline constexpr const char* kGameModuleStampPath = "build/game.engine";
inline constexpr const char* kGameSourceDir = "src/";

class GameCodeController {
public:
    GameCodeController(EditorContext& context, const AssetNameResolver& assets);
    ~GameCodeController();
    VT_NON_COPYABLE(GameCodeController);

    // Starts loading <root>/build/game.wasm if it exists (project open or restore). True if a load started;
    // scene components of the module's types wait as pending components until it is ready.
    bool LoadFromProject(const std::string& root);
    // Call every frame (also when no frame is drawn): swaps in a module whose compilation finished. True if
    // something changed (redraw).
    bool Poll();
    bool Loading() const { return m_game->Loading(); }
    // Changed project paths: reloads a new module; notes source changes for the automatic build.
    void OnFilesChanged(const std::string& root, const std::vector<std::string>& paths, f64 now);
    // Unloads the module (project closed or replaced).
    void Unload();
    // Whether <root>/build/game.wasm has to be built again before it runs on `engineVersion`: the project has
    // game code and a module whose stamp (kGameModuleStampPath) is missing or names another engine. Returns
    // the stamp's version ("none" without one) if so, empty if the module can run. An objects cache hit does
    // not make an old module current: the module itself was linked for the engine in its stamp.
    static std::string OutdatedModule(const std::string& root, const std::string& engineVersion);
    // Writes the starter game code (src/game.cpp) into a project without sources. Returns the written
    // project path, or empty if the project already has game code.
    static std::string WriteStarterCode(const std::string& root);
    static std::string_view StarterCode();
    // The starter input map (settings/input.vtinput with the actions the starter code asks for), written when
    // the project has none. Returns the written project path or empty.
    static std::string WriteStarterInputMap(const std::string& root);
    static std::string_view StarterInputMap();

    // Call every frame before the editor ticks: starts the game on Play, runs it while playing.
    void Tick(f32 deltaSeconds);
    // Keyboard for the game (Play mode only; released when Play stops).
    void OnKey(u32 keyCode, bool down);
    // The mouse for the game, straight from the input events (not from the UI frame): a press counts when the
    // game has the input and the pointer is locked or over the uncovered viewport image, and its release always
    // follows it, so no click is lost or left held, whatever the frame rate. `canvas` is in canvas pixels.
    // The first click on the viewport while the editor has the input gives it back to the game (not the game's).
    void OnMouseButton(u32 button, bool down, glm::vec2 canvas);
    void OnMouseMove(glm::vec2 canvas);
    void OnMouseWheel(f32 notches);
    void ReleaseKeys() { m_game->Host().ClearKeys(); }
    // Shift+Esc while playing: the keyboard and the mouse go back to the editor (the pointer is unlocked) until the
    // viewport is clicked. False when the game did not have them. A plain Escape stays the game's (its menu).
    bool ReleaseInput();

    // Automatic build: true once the debounce time after a source change has passed (then it resets).
    bool TakeBuildRequest(f64 now);
    void SetAutoBuild(bool enabled) { m_autoBuild = enabled; }
    bool AutoBuild() const { return m_autoBuild; }

    // Scene components of unknown types (from LoadScene); added when the module registers their types.
    void SetPendingComponents(std::vector<PendingComponent> pending);
    const std::vector<PendingComponent>& PendingComponents() const { return m_pending; }

    bool Loaded() const { return m_game->Loaded(); }
    const GameCode& Game() const { return *m_game; }
    // The curves game code may query (module ABI 4).
    void SetGeometry(const GeometryLibrary* geometry) { m_game->Host().SetGeometry(geometry); }
    void SetAnimations(const AnimationLibrary* animations) { m_game->Host().SetAnimations(animations); }
    // Mesh and material names for the module's lookups (ABI 8).
    void SetCatalog(const AssetCatalog* catalog) { m_game->Host().SetCatalog(catalog); }
    // Game flow (ABI 8): the time scale the module set (the world systems and particles run at it), and its
    // scene reset request (the application restores the scene, then calls RestartPlay).
    f32 TimeScale() const { return m_game->Host().TimeScale(); }
    bool TakeSceneResetRequest() { return m_game->Host().TakeSceneResetRequest(); }
    void RestartPlay() { m_game->BeginPlay(false); }
    // The running simulation (null outside Play) for the module's physics calls.
    void SetPhysics(IPhysicsWorld* physics) { m_game->Host().SetPhysics(physics); }
    // Short state for the status bar ("Game code: 2 systems", "Game code stopped: ...").
    const std::string& StatusText() const { return m_statusText; }

private:
    void ReleaseMouseButtons(); // the held buttons up for the game (Stop, Shift+Esc)
    bool LoadFile(const std::string& path, bool reload);
    void FinishLoad();
    void ApplyPending();

    EditorContext& m_context;
    const AssetNameResolver& m_assets;
    std::unique_ptr<JobSystem> m_jobs; // declared before the loader and the game code: destroyed after them
    std::unique_ptr<ModuleLoader> m_loader;
    std::unique_ptr<GameCode> m_game;
    std::vector<PendingComponent> m_pending;
    std::string m_statusText;
    bool m_playing = false;
    bool m_wasLocked = false; // the pointer was locked last frame (a lost lock with Shift down is Shift+Esc)
    bool m_loadIsReload = false;
    bool m_autoBuild = true;
    f64 m_buildAt = -1.0; // when the debounced automatic build is due (< 0: none)
};

} // namespace vt::editor
