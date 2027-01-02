#include "core/EditorContext.h"

#include <algorithm>
#include <cstring>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <imgui.h>

#include "core/DemoProject.h"
#include "core/Format.h"
#include "core/Log.h"
#include "geometry/curves/Nurbs.h"
#include "physics/PhysicsComponents.h"
#include "scene/CameraView.h"
#include "scene/ModelInstance.h"
#include "scene/Particles.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

namespace {

std::unique_ptr<ProjectFiles> MakeDemoFiles() {
    auto store = std::make_unique<MemoryFileStore>();
    for (const DemoFile& file : DemoProjectFiles()) {
        store->Seed(std::string(file.path), std::string(file.text), file.size);
    }
    return std::make_unique<ProjectFiles>(std::move(store));
}

} // namespace

EditorContext::EditorContext(World& world, AssetCatalog& catalog)
    : m_world(world), m_catalog(catalog), m_files(MakeDemoFiles()) {}

void EditorContext::SetProjectRoot(std::string root) {
    m_projectRoot = std::move(root);
    m_files = m_projectRoot.empty() ? MakeDemoFiles() : std::make_unique<ProjectFiles>(MakeDiskFileStore(m_projectRoot));
    ++m_projectFilesRevision;
}

namespace {

// The command that gives `entity` this Visibility (removing the component when nothing is hidden).
std::unique_ptr<IUndoableCommand> MakeSetVisibility(World& world, Entity entity, Visibility visibility, std::string name) {
    if (!visibility.hiddenInEditor && !visibility.hiddenInGame) {
        return MakeRemoveComponent<Visibility>(world, entity, std::move(name));
    }
    return MakeSetComponent(world, entity, visibility, false, std::move(name));
}

} // namespace

void EditorContext::SetHiddenInEditor(Entity entity, bool hidden) {
    if (!m_world.IsAlive(entity)) {
        return;
    }
    auto composite = std::make_unique<CompositeCommand>(hidden ? "Hide in editor" : "Show in editor");
    std::vector<Entity> pending{entity};
    const SceneHierarchy& hierarchy = Hierarchy();
    while (!pending.empty()) {
        const Entity e = pending.back();
        pending.pop_back();
        Visibility visibility;
        if (const Visibility* current = m_world.GetConst<Visibility>(e)) {
            visibility = *current;
        }
        if (visibility.hiddenInEditor != hidden) {
            visibility.hiddenInEditor = hidden;
            composite->Add(MakeSetVisibility(m_world, e, visibility, ""));
        }
        const std::vector<Entity>& children = hierarchy.ChildrenOf(e);
        pending.insert(pending.end(), children.begin(), children.end());
    }
    if (!composite->Empty()) {
        Execute(std::move(composite));
    }
}

void EditorContext::SetHiddenInGame(Entity entity, bool hidden) {
    if (!m_world.IsAlive(entity)) {
        return;
    }
    Visibility visibility;
    if (const Visibility* current = m_world.GetConst<Visibility>(entity)) {
        visibility = *current;
    }
    if (visibility.hiddenInGame == hidden) {
        return;
    }
    visibility.hiddenInGame = hidden;
    Execute(MakeSetVisibility(m_world, entity, visibility, hidden ? "Hide in game" : "Show in game"));
}

bool EditorContext::HiddenInEditor(Entity entity) const {
    return IsHidden(m_world.GetConst<Visibility>(entity), VisibilityView::Editor);
}

bool EditorContext::HiddenInGame(Entity entity) const {
    return IsHidden(m_world.GetConst<Visibility>(entity), VisibilityView::Game);
}

void EditorContext::FilesChanged(const FileChangeSet& changes) {
    ++m_projectFilesRevision;
    if (m_fileChangeHandler && !changes.Empty()) {
        m_fileChangeHandler(changes);
    }
}

const SceneHierarchy& EditorContext::Hierarchy() {
    // The undo revision covers every edit made through the editor; play-mode systems change transforms
    // only, which do not affect the hierarchy.
    if (m_hierarchyDirty || m_hierarchyRevision != m_undo.Revision()) {
        m_hierarchy.Build(m_world);
        m_hierarchyDirty = false;
        m_hierarchyRevision = m_undo.Revision();
    }
    return m_hierarchy;
}

void EditorContext::Execute(std::unique_ptr<IUndoableCommand> command) {
    if (!command) {
        return;
    }
    CommandContext context = Commands();
    m_undo.Execute(context, std::move(command));
}

void EditorContext::UndoLast() {
    if (m_mode != EditorMode::Edit) {
        return; // the play state is not undoable; Stop restores the scene
    }
    const std::string name(m_undo.UndoName());
    CommandContext context = Commands();
    if (m_undo.Undo(context)) {
        SetStatus("Undo: " + name);
    }
}

void EditorContext::RedoLast() {
    if (m_mode != EditorMode::Edit) {
        return;
    }
    CommandContext context = Commands();
    if (m_undo.Redo(context)) {
        SetStatus("Redo: " + std::string(m_undo.UndoName()));
    }
}

Entity EditorContext::CreateWith(std::string commandName, std::function<void(World&, Entity)> fill, Entity parent,
                                 glm::vec3 position) {
    auto command = std::make_unique<CreateEntitiesCommand>(
        std::move(commandName), [fill = std::move(fill), parent, position](World& world) {
            const Entity e = world.Create();
            LocalTransform local;
            local.position = position;
            world.Add(e, local);
            if (!parent.IsNull() && world.IsAlive(parent)) {
                world.Add(e, Parent{parent});
            }
            fill(world, e);
            return std::vector<Entity>{e};
        });
    CreateEntitiesCommand* raw = command.get();
    Execute(std::move(command));
    // In Play mode the command is dropped after execution; the selection still holds the entity.
    return m_undo.Recording() ? raw->Created().front() : m_selection.Primary();
}

Entity EditorContext::CreateEmpty(const std::string& name, Entity parent, glm::vec3 position) {
    return CreateWith("Create " + name, [name](World& world, Entity e) { world.Add(e, Name{name}); }, parent, position);
}

Entity EditorContext::CreateFromPrototype(const AssetCatalog::Prototype& prototype, Entity parent, glm::vec3 position) {
    return CreateWith(
        "Create " + prototype.name,
        [prototype](World& world, Entity e) {
            world.Add(e, Name{prototype.name});
            world.Add(e, MeshRenderer{prototype.mesh, prototype.material, true});
        },
        parent, position);
}

Entity EditorContext::CreatePhysicsObject(PhysicsPreset preset, Entity parent, glm::vec3 position) {
    const char* const prototypeName = preset == PhysicsPreset::Ball ? "Sphere" : "Cube";
    std::optional<AssetCatalog::Prototype> prototype;
    for (const AssetCatalog::Prototype& p : m_catalog.Prototypes()) {
        if (p.name == prototypeName) {
            prototype = p;
        }
    }
    const std::string name = PhysicsPresetName(preset);
    return CreateWith(
        "Create " + name,
        [preset, prototype, name](World& world, Entity e) {
            world.Add(e, Name{name});
            if (prototype) {
                world.Add(e, MeshRenderer{prototype->mesh, prototype->material, true});
            }
            Collider collider;
            if (preset == PhysicsPreset::Ball) {
                collider.shape = static_cast<u32>(ColliderShape::Sphere);
                collider.radius = 0.5f; // the Sphere prototype's radius
            }
            world.Add(e, collider);
            if (preset == PhysicsPreset::Ground) {
                world.Get<LocalTransform>(e)->scale = glm::vec3(20.0f, 0.5f, 20.0f); // static: no RigidBody
            } else {
                world.Add(e, RigidBody{});
            }
        },
        parent, position);
}

Entity EditorContext::CreateUiElement(UiPreset preset, Entity parent) {
    const std::string name = UiPresetName(preset);
    const Entity uiParent = m_world.IsAlive(parent) && m_world.Has<UiRect>(parent) ? parent : kNullEntity;
    return CreateWith(
        "Create " + name,
        [preset, name](World& world, Entity e) {
            world.Add(e, Name{name});
            UiRect rect;
            switch (preset) {
            case UiPreset::Panel:
                rect.size = glm::vec2(420.0f, 260.0f);
                world.Add(e, UiPanel{});
                break;
            case UiPreset::Text:
                rect.size = glm::vec2(320.0f, 60.0f);
                world.Add(e, UiText{});
                break;
            case UiPreset::Button: {
                rect.size = glm::vec2(240.0f, 64.0f);
                world.Add(e, UiButton{});
                UiText label;
                label.text = "Button";
                label.size = 28.0f;
                world.Add(e, label);
                break;
            }
            case UiPreset::Slider:
                rect.size = glm::vec2(320.0f, 32.0f);
                world.Add(e, UiSlider{});
                break;
            }
            world.Add(e, rect);
        },
        uiParent, glm::vec3(0.0f));
}

Entity EditorContext::CreateLight(LightType type, Entity parent, glm::vec3 position) {
    static const char* const kNames[] = {"Directional Light", "Point Light", "Spot Light"};
    const char* name = kNames[static_cast<u32>(type)];
    return CreateWith(
        std::string("Create ") + name,
        [type, name](World& world, Entity e) {
            world.Add(e, Name{name});
            Light light;
            light.type = static_cast<u32>(type);
            light.intensity = type == LightType::Directional ? 1.0f : type == LightType::Ambient ? 0.1f : 10.0f;
            world.Add(e, light);
            if (type == LightType::Directional || type == LightType::Spot) {
                // Shine downwards and forwards.
                world.Get<LocalTransform>(e)->rotation =
                    glm::quatLookAt(glm::normalize(glm::vec3(0.3f, -1.0f, -0.4f)), glm::vec3(0, 0, -1));
            }
        },
        parent, position);
}

Entity EditorContext::CreateCamera(Entity parent) {
    const bool hasActive = FindActiveCameraPose(m_world).has_value();
    glm::mat4 pose = glm::inverse(m_camera.View()); // the editor camera's world matrix
    if (!parent.IsNull() && m_world.IsAlive(parent)) {
        pose = glm::inverse(WorldMatrix(m_world, parent)) * pose;
    }
    const glm::vec3 position(pose[3]);
    const glm::mat3 axes(glm::normalize(glm::vec3(pose[0])), glm::normalize(glm::vec3(pose[1])),
                         glm::normalize(glm::vec3(pose[2]))); // without a parent's scale
    const glm::quat rotation = glm::quat_cast(axes);
    return CreateWith(
        "Create Camera",
        [hasActive, rotation](World& world, Entity e) {
            world.Add(e, Name{"Camera"});
            vt::Camera camera;
            camera.active = !hasActive;
            world.Add(e, camera);
            world.Get<LocalTransform>(e)->rotation = glm::normalize(rotation);
        },
        parent, position);
}

Entity EditorContext::CreateParticleEmitter(Entity parent, glm::vec3 position) {
    return CreateWith(
        "Create Particle emitter",
        [](World& world, Entity e) {
            world.Add(e, Name{"Particle emitter"});
            world.Add(e, ParticleEmitter{});
        },
        parent, position);
}

Entity EditorContext::CreateCurve(CurvePreset preset, Entity parent, glm::vec3 position) {
    if (m_geometry == nullptr) {
        return kNullEntity;
    }
    const u32 curve = m_geometry->CreateCurve(MakeCurvePreset(preset));
    if (curve == 0) {
        SetStatus("The curve could not be created");
        return kNullEntity;
    }
    const std::string name = std::string(CurvePresetName(preset)) + " Curve";
    return CreateWith(
        "Create " + name,
        [name, curve](World& world, Entity e) {
            world.Add(e, Name{name});
            CurveRenderer renderer;
            renderer.curve = curve;
            world.Add(e, renderer);
        },
        parent, position);
}

Entity EditorContext::CreateCurveEntity(u32 curve, const std::string& name, CurveRenderer renderer, Entity parent,
                                       const LocalTransform& local) {
    renderer.curve = curve;
    return CreateWith(
        "Create " + name,
        [name, renderer, local](World& world, Entity e) {
            world.Add(e, Name{name});
            *world.Get<LocalTransform>(e) = local;
            world.Add(e, renderer);
        },
        parent, local.position);
}

Entity EditorContext::CreateSurface(SurfacePreset preset, Entity parent, glm::vec3 position) {
    if (m_geometry == nullptr) {
        return kNullEntity;
    }
    const std::optional<u32> mesh = m_geometry->CreateSurfaceMesh(MakeSurfacePreset(preset));
    if (!mesh) {
        SetStatus("The surface could not be created");
        return kNullEntity;
    }
    const std::string name = SurfacePresetName(preset);
    const u32 material = m_catalog.FindMaterial("Default").value_or(0);
    return CreateWith(
        "Create " + name,
        [name, mesh = *mesh, material](World& world, Entity e) {
            world.Add(e, Name{name});
            world.Add(e, MeshRenderer{mesh, material, true});
        },
        parent, position);
}

Entity EditorContext::InstantiateModel(const AssetCatalog::Model& model, Entity parent, glm::vec3 position) {
    const GpuModel* gpuModel = &model.model; // catalog models outlive the commands (released at shutdown)
    const std::string name = model.name;
    auto command = std::make_unique<CreateEntitiesCommand>("Create " + name, [gpuModel, name, parent, position](World& world) {
        ModelInstanceOptions options;
        options.parent = parent;
        options.transform.position = position;
        const Entity root = vt::InstantiateModel(world, *gpuModel, options);
        world.Add(root, Name{name});
        std::vector<Entity> created{root};
        world.Select<const Parent>().EachWithEntity([&](Entity e, const Parent& p) {
            if (p.entity == root) {
                created.push_back(e);
            }
        });
        return created;
    });
    CreateEntitiesCommand* raw = command.get();
    Execute(std::move(command));
    return m_undo.Recording() ? raw->Created().front() : m_selection.Primary();
}

void EditorContext::AcceptAssetDrop(Entity parent, glm::vec3 position) {
    if (!ImGui::BeginDragDropTarget()) {
        return;
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("VT_MODEL")) {
        const AssetCatalog::Model* model = nullptr;
        std::memcpy(&model, payload->Data, sizeof(model));
        InstantiateModel(*model, parent, position);
    } else if (const ImGuiPayload* shape = ImGui::AcceptDragDropPayload("VT_PROTOTYPE")) {
        const AssetCatalog::Prototype* prototype = nullptr;
        std::memcpy(&prototype, shape->Data, sizeof(prototype));
        CreateFromPrototype(*prototype, parent, position);
    }
    ImGui::EndDragDropTarget();
}

void EditorContext::DeleteSelection() {
    if (m_selection.Empty()) {
        return;
    }
    std::vector<Entity> roots(m_selection.Entities().begin(), m_selection.Entities().end());
    Execute(std::make_unique<DestroyEntitiesCommand>(std::move(roots)));
}

std::vector<Entity> EditorContext::TopmostSelected() const {
    std::vector<Entity> roots;
    for (const Entity e : m_selection.Entities()) {
        const bool covered = std::any_of(m_selection.Entities().begin(), m_selection.Entities().end(), [&](Entity other) {
            return other != e && IsSelfOrAncestor(m_world, other, e);
        });
        if (!covered && m_world.IsAlive(e)) {
            roots.push_back(e);
        }
    }
    return roots;
}

void EditorContext::DuplicateSelection() {
    if (m_selection.Empty()) {
        return;
    }
    // Only the topmost selected entities: a selected child is copied with its selected ancestor.
    const std::vector<Entity> roots = TopmostSelected();
    const usize count = roots.size();
    Execute(std::make_unique<CreateEntitiesCommand>(
        count == 1 ? "Duplicate" : "Duplicate " + std::to_string(count) + " entities",
        [roots](World& world) { return DuplicateSubtrees(world, roots); }, count));
}

void EditorContext::CopySelection() {
    const std::vector<Entity> roots = TopmostSelected();
    if (roots.empty()) {
        return;
    }
    const usize count = m_clipboard.Copy(m_world, Hierarchy(), roots);
    SetStatus(count == 1 ? std::string("Copied 1 entity") : Format("Copied {} entities", count));
}

void EditorContext::CutSelection() {
    if (m_selection.Empty()) {
        return;
    }
    CopySelection();
    DeleteSelection();
}

Entity EditorContext::PasteParent() const {
    const Entity primary = m_selection.Primary();
    return m_world.IsAlive(primary) ? ParentOf(m_world, primary) : kNullEntity;
}

void EditorContext::Paste(Entity parent) {
    if (m_clipboard.Empty() || m_mode != EditorMode::Edit) {
        return;
    }
    const usize count = m_clipboard.RootCount();
    const EntityClipboard clipboard = m_clipboard; // the command keeps its own copy until it has run
    Execute(std::make_unique<CreateEntitiesCommand>(
        count == 1 ? "Paste" : "Paste " + std::to_string(count) + " entities",
        [clipboard, parent](World& world) { return clipboard.Paste(world, parent); }, count));
}

void EditorContext::Reparent(Entity entity, Entity parent) {
    Execute(MakeReparent(m_world, entity, parent));
}

void EditorContext::MoveInto(Entity dragged, Entity parent) {
    if (!m_selection.Contains(dragged)) {
        Reparent(dragged, parent);
        return;
    }
    std::vector<std::unique_ptr<IUndoableCommand>> moves;
    for (const Entity e : TopmostSelected()) {
        if (std::unique_ptr<IUndoableCommand> move = MakeReparent(m_world, e, parent)) {
            moves.push_back(std::move(move));
        }
    }
    if (moves.empty()) {
        return;
    }
    auto composite = std::make_unique<CompositeCommand>(moves.size() == 1 ? std::string("Reparent")
                                                                           : Format("Move {} entities", moves.size()));
    for (std::unique_ptr<IUndoableCommand>& move : moves) {
        composite->Add(std::move(move));
    }
    Execute(std::move(composite));
}

Entity EditorContext::GroupSelection() {
    const std::vector<Entity> roots = TopmostSelected();
    if (roots.empty()) {
        return kNullEntity;
    }
    Entity parent = ParentOf(m_world, roots.front());
    glm::vec3 center(0.0f);
    for (const Entity e : roots) {
        if (ParentOf(m_world, e) != parent) {
            parent = kNullEntity; // different parents: the group goes to the root
        }
        center += glm::vec3(WorldMatrix(m_world, e)[3]);
    }
    center /= static_cast<f32>(roots.size());
    const glm::vec3 local = LocalForWorld(m_world, parent, glm::translate(glm::mat4(1.0f), center)).position;
    auto command = std::make_unique<GroupEntitiesCommand>(roots, parent, local);
    GroupEntitiesCommand* raw = command.get();
    Execute(std::move(command));
    return m_undo.Recording() ? raw->Group() : m_selection.Primary();
}

void EditorContext::Rename(Entity entity, const std::string& name) {
    if (!m_world.IsAlive(entity)) {
        return;
    }
    EditComponent(entity, Name{name}, false, "Rename");
}

std::pair<glm::vec3, f32> EditorContext::Bounds(Entity entity) const {
    const glm::mat4 world = WorldMatrix(m_world, entity);
    const glm::vec3 center(world[3]);
    const f32 scale = std::max({glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])),
                                glm::length(glm::vec3(world[2]))});
    // Engine primitives are unit sized (radius about 0.87 for the unit cube); lights get a small radius.
    const f32 radius = m_world.Has<MeshRenderer>(entity) ? 0.87f * scale : 1.0f;
    // A curve or surface: the sphere around its control points (they bound the shape).
    if (m_geometry != nullptr) {
        if (const std::optional<GeometryTarget> target = m_geometry->TargetOf(m_world, entity)) {
            const std::vector<glm::dvec4>& points = target->kind == GeometryKind::Curve
                                                        ? m_geometry->Library().Curve(target->id)->data.points
                                                        : m_geometry->Library().Surface(target->id)->data.points;
            const ControlBounds bounds = ComputeControlBounds(points);
            return {glm::vec3(world * glm::vec4(glm::vec3(bounds.center), 1.0f)),
                    std::max(static_cast<f32>(bounds.radius) * scale, 0.5f)};
        }
    }
    return {center, radius};
}

void EditorContext::FocusSelection() {
    const Entity primary = m_selection.Primary();
    if (!m_world.IsAlive(primary)) {
        return;
    }
    const auto [center, radius] = Bounds(primary);
    m_camera.Frame(center, radius);
}

void EditorContext::Play() {
    if (m_mode == EditorMode::Paused) {
        m_mode = EditorMode::Play;
        m_events.Post(ModeChangedEvent{m_mode});
        return;
    }
    if (m_mode != EditorMode::Edit) {
        return;
    }
    m_undo.BreakMerge();
    m_playSnapshot.Clear();
    m_playSnapshot.CaptureAll(m_world);
    m_selection.Clear(); // nothing is selected while the game runs (Play and Pause)
    m_playScenePhysics = m_scenePhysics;
    m_undo.SetRecording(false);
    m_mode = EditorMode::Play;
    m_events.Post(ModeChangedEvent{m_mode});
    VT_LOG_INFO("editor: play ({} entities captured, {} KiB)", m_playSnapshot.Entities().size(),
                m_playSnapshot.ByteSize() / 1024);
}

void EditorContext::RestartPlay() {
    if (m_mode == EditorMode::Edit) {
        return;
    }
    if (!m_playSnapshot.RestoreExact(m_world)) { // the snapshot stays for the next reset and for Stop
        VT_LOG_WARN("editor: some entities could not be restored by the scene reset");
    }
    m_selection.Clear();
    if (!(m_scenePhysics == m_playScenePhysics)) {
        ResetScenePhysics(m_playScenePhysics);
    }
    m_hierarchyDirty = true;
}

void EditorContext::Pause() {
    if (m_mode == EditorMode::Play) {
        m_mode = EditorMode::Paused;
        m_events.Post(ModeChangedEvent{m_mode});
    }
}

void EditorContext::Stop() {
    if (m_mode == EditorMode::Edit) {
        return;
    }
    if (!m_playSnapshot.RestoreExact(m_world)) {
        VT_LOG_WARN("editor: some entities could not be restored after Play");
    }
    m_playSnapshot.Clear();
    m_selection.Clear();
    if (!(m_scenePhysics == m_playScenePhysics)) {
        ResetScenePhysics(m_playScenePhysics);
    }
    m_undo.SetRecording(true);
    m_mode = EditorMode::Edit;
    m_hierarchyDirty = true;
    m_events.Post(ModeChangedEvent{m_mode});
    VT_LOG_INFO("editor: stop (scene restored)");
}

void EditorContext::EditScenePhysics(ScenePhysics value, bool continuous, std::string name) {
    if (value == m_scenePhysics) {
        return;
    }
    Execute(std::make_unique<SetValueCommand<ScenePhysics>>(std::move(name), m_scenePhysics, m_scenePhysicsRevision,
                                                            std::move(value), continuous));
}

void EditorContext::EditInputMap(InputMap value, bool continuous, std::string name) {
    if (value == m_inputMap) {
        return;
    }
    Execute(std::make_unique<SetValueCommand<InputMap>>(std::move(name), m_inputMap, m_inputMapRevision, std::move(value),
                                                        continuous));
}

void EditorContext::ResetInputMap(InputMap value) {
    m_inputMap = std::move(value);
    ++m_inputMapRevision;
}

void EditorContext::ResetScenePhysics(ScenePhysics value) {
    m_scenePhysics = std::move(value);
    ++m_scenePhysicsRevision;
}

void EditorContext::DropPlaySelection() {
    if (m_mode != EditorMode::Edit && !m_selection.Empty()) {
        m_selection.Clear();
    }
}

void EditorContext::Tick(f32 deltaSeconds) {
    DropPlaySelection();
    if (m_mode != EditorMode::Play) {
        return;
    }
    for (const GameSystem& system : m_systems) {
        system(m_world, deltaSeconds);
    }
}

void EditorContext::ReplaceScene(const std::function<void(World&)>& build) {
    if (m_mode != EditorMode::Edit) {
        Stop();
    }
    std::vector<Entity> all;
    m_world.ForEachEntity([&](Entity e) { all.push_back(e); });
    for (const Entity e : all) {
        m_world.Destroy(e);
    }
    build(m_world);
    ResetScenePhysics(); // the loader sets the scene's own settings after this
    m_selection.Clear();
    m_undo.Clear();
    m_hierarchyDirty = true;
    m_events.Post(SceneReplacedEvent{});
}

void EditorContext::AgeStatus(f32 deltaSeconds) {
    if (m_status.empty()) {
        return;
    }
    m_statusAge += deltaSeconds;
    if (m_statusAge > 4.0f) {
        m_status.clear();
    }
}

} // namespace vt::editor
