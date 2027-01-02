#pragma once

// The facade every panel works through (Architecture 12.1): the scene, the selection, undo/redo, events,
// the editor mode (Edit/Play/Paused), the viewport camera and the services the application provides.
// Scene edits go through Execute() so that they are undoable; in Play mode they apply to the play state
// and are not recorded.

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <string>
#include <vector>

#include "asset/AssetCatalog.h"
#include "core/EditorCamera.h"
#include "core/EditorEvents.h"
#include "core/EditorTypes.h"
#include "core/EntityClipboard.h"
#include "core/EntityCommands.h"
#include "core/AnimationEditor.h"
#include "core/GeometryEditor.h"
#include "core/InterfaceScale.h"
#include "core/ProjectFiles.h"
#include "core/ProjectSession.h"
#include "core/Selection.h"
#include "core/UndoStack.h"
#include "core/ViewportServices.h"
#include "core/InputUsage.h"
#include "input/InputActions.h"
#include "physics/ScenePhysics.h"
#include "ecs/EntitySnapshot.h"
#include "scene/CameraView.h"
#include "ecs/World.h"
#include "render/FrameUniforms.h"
#include "render/GpuLoadGovernor.h"
#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"
#include "ui/UiSystem.h"

namespace vt::editor {

// A gameplay system run every frame in Play mode (until user modules arrive, the built-in ones).
using GameSystem = std::function<void(World&, f32 deltaSeconds)>;

class EditorContext {
public:
    EditorContext(World& world, AssetCatalog& catalog);
    VT_NON_COPYABLE(EditorContext);

    World& GetWorld() { return m_world; }
    const World& GetWorld() const { return m_world; }
    AssetCatalog& Catalog() { return m_catalog; }
    Selection& GetSelection() { return m_selection; }
    const Selection& GetSelection() const { return m_selection; }
    UndoStack& Undo() { return m_undo; }
    EventQueue& Events() { return m_events; }
    EditorCamera& Camera() { return m_camera; }
    const EditorCamera& Camera() const { return m_camera; }

    // Child lists of the current scene (rebuilt at most once per frame, after changes).
    const SceneHierarchy& Hierarchy();
    void MarkSceneChanged() { m_hierarchyDirty = true; }

    // ---- Scene edits (undoable in Edit mode) ----
    void Execute(std::unique_ptr<IUndoableCommand> command);
    void UndoLast();
    void RedoLast();
    // Continuous edit of a component (drag): merges with the previous one until EndContinuousEdit.
    template <ComponentType T>
    void EditComponent(Entity entity, const T& value, bool continuous, std::string name = "Edit") {
        Execute(MakeSetComponent(m_world, entity, value, continuous, std::move(name)));
    }
    void EndContinuousEdit() { m_undo.BreakMerge(); }

    // Creation helpers; `position` is local to `parent`. The new entity becomes the selection.
    Entity CreateEmpty(const std::string& name, Entity parent, glm::vec3 position = glm::vec3(0.0f));
    Entity CreateFromPrototype(const AssetCatalog::Prototype& prototype, Entity parent,
                               glm::vec3 position = glm::vec3(0.0f));
    Entity CreateLight(LightType type, Entity parent, glm::vec3 position = glm::vec3(0.0f));
    // A camera at the editor camera's eye, looking the same way (inactive if the scene already has an active
    // camera, so the game keeps its view).
    Entity CreateCamera(Entity parent);
    // A ParticleEmitter (scene/Particles.h) with its defaults; selected, so it previews at once.
    Entity CreateParticleEmitter(Entity parent, glm::vec3 position = glm::vec3(0.0f));
    Entity InstantiateModel(const AssetCatalog::Model& model, Entity parent, glm::vec3 position = glm::vec3(0.0f));
    // A shape with a Collider (and a dynamic RigidBody, except the ground) using the Cube / Sphere
    // prototype's mesh when the catalog has one.
    Entity CreatePhysicsObject(PhysicsPreset preset, Entity parent, glm::vec3 position = glm::vec3(0.0f));
    // A game UI element at the screen centre, or inside `parent` if that is a UI element too.
    Entity CreateUiElement(UiPreset preset, Entity parent);
    // A new curve or surface asset (GeometryEditor) and an entity that shows it; null if no geometry editor
    // is set or the asset could not be made.
    Entity CreateCurve(CurvePreset preset, Entity parent, glm::vec3 position = glm::vec3(0.0f));
    Entity CreateSurface(SurfacePreset preset, Entity parent, glm::vec3 position = glm::vec3(0.0f));
    // An entity showing an existing curve with `renderer`'s settings (the curve id is taken from `curve`).
    Entity CreateCurveEntity(u32 curve, const std::string& name, CurveRenderer renderer, Entity parent,
                             const LocalTransform& local);

    // Curves and surfaces (null in tests that do not need them).
    void SetGeometry(GeometryEditor* geometry) { m_geometry = geometry; }
    GeometryEditor* Geometry() { return m_geometry; }
    // Animation clips (null in tests that do not need them).
    void SetAnimation(AnimationEditor* animation) { m_animation = animation; }
    AnimationEditor* Animation() { return m_animation; }
    // Drop target for Content Browser payloads (models and shapes): creates the dropped asset.
    void AcceptAssetDrop(Entity parent, glm::vec3 position);
    void DeleteSelection();
    void DuplicateSelection();
    // The entity clipboard (EntityClipboard): Copy keeps copies of the selection's topmost subtrees, Cut also
    // deletes them (undoable), Paste creates the copies under `parent` (null: at the root; one undo step,
    // the pasted roots selected). PasteParent() is where Ctrl+V pastes: next to the primary selection.
    void CopySelection();
    void CutSelection();
    void Paste(Entity parent);
    Entity PasteParent() const;
    bool CanPaste() const { return !m_clipboard.Empty(); }
    void Reparent(Entity entity, Entity parent);
    // Moves `dragged` under `parent` (null: to the root); when `dragged` is selected, the whole selection
    // moves (its topmost entities, one undo step). Moves into itself or a descendant are skipped.
    void MoveInto(Entity dragged, Entity parent);
    // Puts the selection's topmost entities into a new "Group" entity at their centre (under their common
    // parent, else at the root). Returns the group (null if nothing was selected).
    Entity GroupSelection();
    // The selected entities without those whose ancestor is selected too.
    std::vector<Entity> TopmostSelected() const;
    void Rename(Entity entity, const std::string& name);
    // Hiding (Visibility), undoable. In the editor: the entity and its descendants (the Outliner's eye). In
    // the game: the entity only (Details panel). The component is removed when neither flag is set.
    void SetHiddenInEditor(Entity entity, bool hidden);
    void SetHiddenInGame(Entity entity, bool hidden);
    bool HiddenInEditor(Entity entity) const;
    bool HiddenInGame(Entity entity) const;
    // Frames the primary selection in the viewport.
    void FocusSelection();
    // World-space bounding sphere estimate of an entity (unit mesh bounds scaled), for focusing.
    std::pair<glm::vec3, f32> Bounds(Entity entity) const;

    // ---- Modes ----
    EditorMode Mode() const { return m_mode; }
    void Play();   // Edit -> Play (captures the scene); Paused -> Play
    void Pause();  // Play -> Paused
    void Stop();   // Play/Paused -> Edit (restores the captured scene)
    // Play/Paused: the scene back as Play captured it, the mode unchanged (the game code's ResetScene).
    void RestartPlay();
    void AddSystem(GameSystem system) { m_systems.push_back(std::move(system)); }
    // The scene's physics settings (gravity, global forces; the Physics panel). Edits are undoable; in Play mode
    // they apply to the running game and Stop brings back the settings from before Play.
    const ScenePhysics& GetScenePhysics() const { return m_scenePhysics; }
    void EditScenePhysics(ScenePhysics value, bool continuous, std::string name = "Edit physics");
    // Replaces the settings without an undo step (a loaded scene, a new scene).
    void ResetScenePhysics(ScenePhysics value = {});
    // Changes on every change of the settings (the running simulation follows it).
    u64 ScenePhysicsRevision() const { return m_scenePhysicsRevision; }

    // Input (the Input panel): the project's input map (settings/input.vtinput; edits are undoable; the game runs
    // with it, also while playing), and where the game code's sources use its actions (scanned by the application).
    const InputMap& GetInputMap() const { return m_inputMap; }
    void EditInputMap(InputMap value, bool continuous, std::string name = "Edit input actions");
    void ResetInputMap(InputMap value = {}); // a loaded or new project (no undo step)
    u64 InputMapRevision() const { return m_inputMapRevision; }
    const InputUsage& GetInputUsage() const { return m_inputUsage; }
    void SetInputUsage(InputUsage usage) { m_inputUsage = std::move(usage); }
    // The game's mouse over the viewport while playing (the Viewport panel writes it every frame; the wheel and the
    // movement add up until the game code takes them).
    // The game's mouse. The input events fill it directly (EditorApp -> GameCodeController), independent of the
    // UI and of the frame rate; the Viewport panel only reports where the image is and whether another window
    // covers it.
    struct GameMouse {
        glm::vec2 position{0.0f}; // viewport image pixels
        bool inside = false;      // over the image, nothing covering it, and the game has the input
        bool held[3] = {false, false, false}; // left, right, middle: pressed for the game and not released yet
        glm::vec2 delta{0.0f};
        f32 wheel = 0.0f;
        glm::vec2 imageOrigin{0.0f}; // the viewport image in canvas pixels (the Viewport panel, every UI frame)
        glm::vec2 imageSize{0.0f};
        bool imageHovered = false;   // the image is the topmost thing under the pointer (last UI frame)
        // The game has the keyboard and the mouse (Play). Play starts focused; Shift+Esc gives them back to the
        // editor, a click on the viewport returns them to the game (that click is not the game's).
        bool focused = false;
    };
    GameMouse& GetGameMouse() { return m_gameMouse; }
    // The Input panel waits for a key to bind: the application hands the next key press here instead of the UI.
    bool CapturingKey() const { return m_capturingKey; }
    void SetCapturingKey(bool capturing) { m_capturingKey = capturing; m_capturedKey.reset(); }
    void CaptureKey(u32 keyCode) { m_capturedKey = keyCode; m_capturingKey = false; }
    std::optional<u32> TakeCapturedKey() { return std::exchange(m_capturedKey, std::nullopt); }

    // Play and Pause select nothing: clears a selection made meanwhile (e.g. by creating an entity).
    void DropPlaySelection();
    // Runs the gameplay systems when playing. Call once per frame before the scene is synchronized.
    void Tick(f32 deltaSeconds);
    // Replaces the scene (clears undo, selection; leaves Play mode first). `build` fills the empty world.
    void ReplaceScene(const std::function<void(World&)>& build);

    // ---- Tools and view state ----
    GizmoTool Tool() const { return m_tool; }
    void SetTool(GizmoTool tool) { m_tool = tool; }
    GizmoSpace Space() const { return m_space; }
    void SetSpace(GizmoSpace space) { m_space = space; }
    RenderDebugMode DebugMode() const { return m_debugMode; }
    void SetDebugMode(RenderDebugMode mode) { m_debugMode = mode; }
    // Size of the interface (Settings panel, Ctrl+= / Ctrl+- / Ctrl+0); the app applies it between frames.
    InterfaceScale& UiScale() { return m_uiScale; }
    bool ShowGrid() const { return m_showGrid; }
    void SetShowGrid(bool show) { m_showGrid = show; }
    // Game view: in Play mode (and paused) the viewport looks through the scene's active Camera, if it has
    // one. The application updates the camera every frame (SetGameCamera).
    bool GameView() const { return m_gameView; }
    void SetGameView(bool on) { m_gameView = on; }
    void SetGameCamera(std::optional<ActiveCamera> camera) { m_gameCamera = std::move(camera); }
    const std::optional<ActiveCamera>& GameCamera() const { return m_gameCamera; }
    bool GameViewActive() const { return m_gameView && m_mode != EditorMode::Edit && m_gameCamera.has_value(); }
    bool ShowLightIcons() const { return m_showLightIcons; }
    void SetShowLightIcons(bool show) { m_showLightIcons = show; }
    // The game UI in the viewport (View > Game UI); Play mode always shows it in the game view.
    bool ShowGameUi() const { return m_showGameUi; }
    void SetShowGameUi(bool show) { m_showGameUi = show; }
    // The game UI's pointer in the viewport image's pixels, with the primary button's edges since the last UI
    // update (filled from the input events by GameCodeController); the game UI runs from it in Play mode.
    UiPointer& GameUiPointer() { return m_uiPointer; }
    const UiPointer& GameUiPointer() const { return m_uiPointer; }

    // ---- Services from the application (may be null in tests) ----
    IViewportRenderer* Viewport() { return m_viewport; }
    void SetViewport(IViewportRenderer* viewport) { m_viewport = viewport; }
    // The Camera Preview panel's renderer (null in tests without a GPU).
    ICameraPreview* CameraPreview() { return m_cameraPreview; }
    void SetCameraPreview(ICameraPreview* preview) { m_cameraPreview = preview; }
    // The GPU load protection (GPU Monitor panel; null in tests without a GPU).
    GpuLoadGovernor* GpuLoad() { return m_gpuLoad; }
    void SetGpuLoad(GpuLoadGovernor* load) { m_gpuLoad = load; }
    // The server project (null when the editor runs on its own).
    ProjectSession* Project() { return m_project; }
    void SetProject(ProjectSession* project) { m_project = project; }
    // Root of the project's working copy in the file system (empty without a project) and a counter that
    // changes whenever its files change (panels re-list them).
    const std::string& ProjectRoot() const { return m_projectRoot; }
    // Also switches the file manager from the demo's sample project to the working copy.
    void SetProjectRoot(std::string root);
    u64 ProjectFilesRevision() const { return m_projectFilesRevision; }
    void ProjectFilesChanged() { ++m_projectFilesRevision; }
    // The file manager's files: the working copy in a project, the in-memory sample project in the demo.
    ProjectFiles& Files() { return *m_files; }
    // Applies what a file manager operation changed: re-lists the files and tells the application (reload
    // assets, mirror to the local folder, mark the project dirty).
    void FilesChanged(const FileChangeSet& changes);
    void SetFileChangeHandler(std::function<void(const FileChangeSet&)> handler) { m_fileChangeHandler = std::move(handler); }

    // A modal task runs (the project import): the editor takes no shortcuts and the game no input meanwhile.
    bool Blocked() const { return m_blocked; }
    void SetBlocked(bool blocked) { m_blocked = blocked; }

    // A status message shown in the status bar for a few seconds.
    void SetStatus(std::string message) { m_status = std::move(message); m_statusAge = 0.0f; }
    const std::string& Status() const { return m_status; }
    void AgeStatus(f32 deltaSeconds);

private:
    CommandContext Commands() { return CommandContext{m_world, m_selection}; }
    Entity CreateWith(std::string commandName, std::function<void(World&, Entity)> fill, Entity parent,
                      glm::vec3 position);

    World& m_world;
    AssetCatalog& m_catalog;
    Selection m_selection;
    EntityClipboard m_clipboard;
    UndoStack m_undo;
    EventQueue m_events;
    EditorCamera m_camera;
    SceneHierarchy m_hierarchy;
    bool m_hierarchyDirty = true;
    u64 m_hierarchyRevision = ~0ull;

    EditorMode m_mode = EditorMode::Edit;
    EntitySnapshot m_playSnapshot;
    std::vector<GameSystem> m_systems;

    GizmoTool m_tool = GizmoTool::Move;
    GizmoSpace m_space = GizmoSpace::World;
    RenderDebugMode m_debugMode = RenderDebugMode::None;
    InterfaceScale m_uiScale;
    bool m_showGrid = true;
    bool m_showLightIcons = true;
    bool m_showGameUi = true;
    UiPointer m_uiPointer;
    bool m_gameView = true;
    std::optional<ActiveCamera> m_gameCamera;
    IViewportRenderer* m_viewport = nullptr;
    ICameraPreview* m_cameraPreview = nullptr;
    GpuLoadGovernor* m_gpuLoad = nullptr;
    ScenePhysics m_scenePhysics;
    ScenePhysics m_playScenePhysics; // the settings from before Play
    u64 m_scenePhysicsRevision = 0;
    InputMap m_inputMap;
    u64 m_inputMapRevision = 0;
    InputUsage m_inputUsage;
    GameMouse m_gameMouse;
    bool m_capturingKey = false;
    std::optional<u32> m_capturedKey;
    ProjectSession* m_project = nullptr;
    GeometryEditor* m_geometry = nullptr;
    AnimationEditor* m_animation = nullptr;
    std::string m_projectRoot;
    u64 m_projectFilesRevision = 0;
    std::unique_ptr<ProjectFiles> m_files;
    std::function<void(const FileChangeSet&)> m_fileChangeHandler;
    std::string m_status;
    bool m_blocked = false;
    f32 m_statusAge = 0.0f;
};

} // namespace vt::editor
