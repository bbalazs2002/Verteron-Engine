#include "script/ScriptHost.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

#include "core/Format.h"
#include "core/Log.h"
#include "module/ModuleLoader.h"
#include "scene/Hierarchy.h"

namespace vt {

namespace {

Entity ToEntity(const VtEntity* entity) {
    return entity != nullptr ? Entity{entity->index, entity->generation} : kNullEntity;
}

// A bounded copy of a module string (the module may pass anything).
std::string ModuleString(const char* text, usize limit = 256) {
    if (text == nullptr) {
        return {};
    }
    return std::string(text, ::strnlen(text, limit));
}

constexpr u32 kMaxQueries = 64;

} // namespace

ScriptHost::ScriptHost(World& world, JobSystem* jobs) : m_world(world), m_jobs(jobs) {
    m_host.abiVersion = VT_MODULE_ABI_VERSION;
    m_host.context = this;
    m_host.log = &Log;
    m_host.componentRegister = &ComponentRegister;
    m_host.componentFind = &ComponentFind;
    m_host.systemRegister = &SystemRegister;
    m_host.queryBegin = &QueryBegin;
    m_host.queryNext = &QueryNext;
    m_host.queryEnd = &QueryEnd;
    m_host.entityCreate = &EntityCreate;
    m_host.entityDestroy = &EntityDestroy;
    m_host.entityAlive = &EntityAlive;
    m_host.componentGet = &ComponentGet;
    m_host.componentAdd = &ComponentAdd;
    m_host.componentRemove = &ComponentRemove;
    m_host.keyDown = &KeyDown;
    m_host.queryParallel = &QueryParallel;
    m_host.curveFind = &CurveFind;
    m_host.curveLength = &CurveLength;
    m_host.curveSample = &CurveSample;
    m_host.curveClosest = &CurveClosest;
    m_host.physicsRaycast = &PhysicsRaycast;
    m_host.bodyApply = &BodyApply;
    m_host.bodyVelocity = &BodyVelocity;
    m_host.physicsContacts = &PhysicsContacts;
    m_host.physicsGravity = &PhysicsGravity;
    m_host.animationFind = &AnimationFind;
    m_host.animationDuration = &AnimationDuration;
    m_host.inputActionFind = &InputActionFind;
    m_host.inputAction = &InputActionQuery;
    m_host.inputQuery = &InputQuery;
    m_host.inputMouse = &InputMouse;
    m_host.inputSetPointerLock = &InputSetPointerLock;
    m_host.entityClone = &EntityClone;
    m_host.meshFind = &MeshFind;
    m_host.materialFind = &MaterialFind;
    m_host.sceneReset = &SceneReset;
    m_host.timeScale = &TimeScaleQuery;
}

ScriptHost::~ScriptHost() {
    ClearRegistrations();
}

void ScriptHost::Log(void*, i32 level, const char* message) {
    const std::string text = ModuleString(message, 2048);
    if (level >= 4) {
        VT_LOG_ERROR("game: {}", text);
    } else if (level == 3) {
        VT_LOG_WARN("game: {}", text);
    } else {
        VT_LOG_INFO("game: {}", text);
    }
}

i32 ScriptHost::ComponentRegister(void* context, const VtComponentDesc* desc) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("componentRegister cannot be called inside ParallelEach");
    if (desc == nullptr || desc->fieldCount > 64) {
        VT_LOG_ERROR("game: invalid component description");
        return -1;
    }
    RuntimeComponentDesc runtime;
    runtime.name = ModuleString(desc->name, 128);
    runtime.version = desc->version;
    runtime.size = desc->size;
    runtime.alignment = desc->alignment;
    for (u32 i = 0; i < desc->fieldCount; ++i) {
        const VtFieldDesc& field = desc->fields[i];
        RuntimeFieldDesc out;
        out.name = ModuleString(field.name, 64);
        out.type = static_cast<FieldType>(field.type <= static_cast<u32>(FieldType::String) ? field.type : 0);
        out.offset = field.offset;
        out.size = field.size;
        out.attributes.hasRange = (field.flags & VT_FIELD_RANGE) != 0;
        out.attributes.rangeMin = field.rangeMin;
        out.attributes.rangeMax = field.rangeMax;
        out.attributes.hidden = (field.flags & VT_FIELD_HIDDEN) != 0;
        out.attributes.readOnly = (field.flags & VT_FIELD_READ_ONLY) != 0;
        out.attributes.color = (field.flags & VT_FIELD_COLOR) != 0;
        out.attributes.enumNames = field.enumNames; // copied by RegisterRuntime
        runtime.fields.push_back(std::move(out));
    }
    if (desc->defaults != nullptr && desc->size <= 4096) {
        const auto* bytes = static_cast<const u8*>(desc->defaults);
        runtime.defaults.assign(bytes, bytes + desc->size);
    }
    std::string error;
    const std::optional<ComponentId> id = self.m_world.Registry().RegisterRuntime(runtime, error);
    if (!id) {
        VT_LOG_ERROR("game: {}", error);
        return -1;
    }
    self.m_components.push_back(*id);
    return *id;
}

i32 ScriptHost::ComponentFind(void* context, const char* name) {
    Self(context).RefuseInParallel("componentFind cannot be called inside ParallelEach");
    const std::optional<ComponentId> id = Self(context).m_world.Registry().FindByName(ModuleString(name, 128));
    return id ? static_cast<i32>(*id) : -1;
}

i32 ScriptHost::SystemRegister(void* context, const char* name, u32 phase, VtSystemFn function, void* user) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("systemRegister cannot be called inside ParallelEach");
    if (function == nullptr || phase > VT_PHASE_LATE_UPDATE) {
        VT_LOG_ERROR("game: system '{}' has no function or an unknown phase", ModuleString(name));
        return -1;
    }
    self.m_systems.push_back(System{ModuleString(name, 64), phase, static_cast<u32>(reinterpret_cast<uintptr_t>(function)),
                                    static_cast<u32>(reinterpret_cast<uintptr_t>(user))});
    return 0;
}

bool ScriptHost::ValidComponent(u32 component) const {
    return component < kMaxComponents && m_world.Registry().IsRegistered(static_cast<ComponentId>(component));
}

bool ScriptHost::CollectChunks(const u32* components, u32 count, u32 writeMask, std::vector<VtChunk>& out) {
    out.clear();
    if (components == nullptr || count == 0 || count > VT_QUERY_MAX_COMPONENTS) {
        return false;
    }
    ComponentMask required;
    std::array<ComponentId, VT_QUERY_MAX_COMPONENTS> ids{};
    for (u32 i = 0; i < count; ++i) {
        if (!ValidComponent(components[i])) {
            return false;
        }
        ids[i] = static_cast<ComponentId>(components[i]);
        required.set(ids[i]);
    }
    const u32 version = m_world.Version();
    for (const auto& archetype : m_world.Archetypes()) {
        if ((archetype->Mask() & required) != required || archetype->EntityCount() == 0) {
            continue;
        }
        for (Chunk& chunk : archetype->Chunks()) {
            if (chunk.count == 0) {
                continue;
            }
            VtChunk item{};
            item.count = chunk.count;
            item.entities = reinterpret_cast<const VtEntity*>(archetype->Entities(chunk));
            for (u32 i = 0; i < count; ++i) {
                const auto column = static_cast<u32>(archetype->ColumnOf(ids[i]));
                if ((writeMask & (1u << i)) != 0) {
                    chunk.columnVersions[column] = version;
                }
                item.columns[i] = archetype->Column(chunk, column);
            }
            out.push_back(item);
        }
    }
    return true;
}

u32 ScriptHost::QueryBegin(void* context, const u32* components, u32 count, u32 writeMask) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("queryBegin cannot be called inside ParallelEach");
    u32 slot = 0;
    while (slot < self.m_queries.size() && self.m_queries[slot].active) {
        ++slot;
    }
    if (slot == self.m_queries.size()) {
        if (slot >= kMaxQueries) {
            VT_LOG_ERROR("game: too many open queries (missing queryEnd?)");
            return 0;
        }
        self.m_queries.emplace_back();
    }
    Query& query = self.m_queries[slot];
    if (!self.CollectChunks(components, count, writeMask, query.chunks)) {
        return 0;
    }
    query.active = true;
    query.next = 0;
    return slot + 1;
}

bool ScriptHost::RunParallel(u32 fn, u32 user) {
    m_parallelError.clear();
    const auto mainThread = std::this_thread::get_id();
    auto run = [this, fn, user, mainThread](u32 begin, u32 end) {
        for (u32 i = begin; i < end; ++i) {
            std::string reason;
            const u32 chunk = static_cast<u32>(reinterpret_cast<uintptr_t>(&m_parallel[i]));
            if (!ModuleLoader::CallFunction(fn, user, chunk, reason)) {
                std::lock_guard lock(m_parallelMutex);
                if (m_parallelError.empty()) {
                    m_parallelError = std::move(reason);
                }
                return; // the system stops; the other chunks of this batch are skipped
            }
            if (std::this_thread::get_id() != mainThread) {
                m_chunksOnWorkers.fetch_add(1, std::memory_order_relaxed);
            }
        }
    };
    const u32 count = static_cast<u32>(m_parallel.size());
    m_inParallel.store(true, std::memory_order_relaxed);
    if (m_jobs != nullptr && m_jobs->WorkerCount() > 0) {
        m_jobs->ParallelFor(count, 1, run);
    } else {
        run(0, count);
    }
    m_inParallel.store(false, std::memory_order_relaxed);
    m_parallelQueries += 1;
    m_parallelChunks += count;
    return m_parallelError.empty();
}

u32 ScriptHost::QueryParallel(void* context, const u32* components, u32 count, u32 writeMask, VtChunkFn fn,
                              void* user) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("ParallelEach cannot be nested");
    if (fn == nullptr || !self.CollectChunks(components, count, writeMask, self.m_parallel)) {
        return 0;
    }
    const u32 chunks = static_cast<u32>(self.m_parallel.size());
    const bool ok = self.RunParallel(static_cast<u32>(reinterpret_cast<uintptr_t>(fn)),
                                     static_cast<u32>(reinterpret_cast<uintptr_t>(user)));
    if (!ok) {
        // The error ends the calling system (m_parallelError outlives the unwinding: no local objects here).
        self.m_parallelError.insert(0, "in ParallelEach: ");
        ModuleLoader::AbortModuleCall(self.m_parallelError.c_str());
    }
    return chunks;
}

i32 ScriptHost::QueryNext(void* context, u32 query, VtChunk* chunk) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("queryNext cannot be called inside ParallelEach");
    if (query == 0 || query > self.m_queries.size() || chunk == nullptr) {
        return 0;
    }
    Query& state = self.m_queries[query - 1];
    if (!state.active || state.next >= state.chunks.size()) {
        return 0;
    }
    *chunk = state.chunks[state.next++];
    return 1;
}

void ScriptHost::QueryEnd(void* context, u32 query) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("queryEnd cannot be called inside ParallelEach");
    if (query != 0 && query <= self.m_queries.size()) {
        self.m_queries[query - 1].active = false;
    }
}

void ScriptHost::EntityCreate(void* context, VtEntity* out) {
    Self(context).RefuseInParallel("Create cannot be called inside ParallelEach");
    // Creating is safe during a system: a new entity has no components, so no query can see it yet.
    const Entity entity = Self(context).m_world.Create();
    if (out != nullptr) {
        *out = VtEntity{entity.index, entity.generation};
    }
}

void ScriptHost::EntityDestroy(void* context, const VtEntity* entity) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("Destroy cannot be called inside ParallelEach");
    const Entity e = ToEntity(entity);
    if (!self.m_world.IsAlive(e)) {
        return;
    }
    if (self.m_inSystem) {
        self.m_deferred.push_back(Deferred{Op::Destroy, e, 0, {}});
    } else {
        self.m_world.Destroy(e);
    }
}

i32 ScriptHost::EntityClone(void* context, const VtEntity* source, VtEntity* out) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("Clone cannot be called inside ParallelEach");
    const Entity from = ToEntity(source);
    if (!self.m_world.IsAlive(from)) {
        return 0;
    }
    // The root is created at once (an entity without components is invisible to queries); the copying is a
    // structural change, deferred like Add while a system runs.
    const Entity copy = self.m_world.Create();
    if (out != nullptr) {
        *out = VtEntity{copy.index, copy.generation};
    }
    if (self.m_inSystem) {
        self.m_deferred.push_back(Deferred{Op::Clone, copy, 0, {}, from});
    } else {
        SceneHierarchy hierarchy;
        hierarchy.Build(self.m_world);
        CopySubtree(self.m_world, hierarchy, from, copy);
    }
    return 1;
}

i32 ScriptHost::EntityAlive(void* context, const VtEntity* entity) {
    Self(context).RefuseInParallel("Alive cannot be called inside ParallelEach");
    return Self(context).m_world.IsAlive(ToEntity(entity)) ? 1 : 0;
}

void* ScriptHost::ComponentGet(void* context, const VtEntity* entity, u32 component, i32 write) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("Get/Read/Has cannot be called inside ParallelEach");
    const Entity e = ToEntity(entity);
    if (!self.ValidComponent(component) || !self.m_world.IsAlive(e) ||
        !self.m_world.HasRaw(e, static_cast<ComponentId>(component))) {
        return nullptr;
    }
    return self.m_world.GetRaw(e, static_cast<ComponentId>(component), write != 0);
}

void ScriptHost::ComponentAdd(void* context, const VtEntity* entity, u32 component, const void* value) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("Add cannot be called inside ParallelEach");
    const Entity e = ToEntity(entity);
    if (!self.ValidComponent(component) || !self.m_world.IsAlive(e)) {
        return;
    }
    const auto id = static_cast<ComponentId>(component);
    std::vector<u8> bytes;
    if (value != nullptr) {
        const u32 size = self.m_world.Registry().Info(id).size;
        bytes.assign(static_cast<const u8*>(value), static_cast<const u8*>(value) + size);
    }
    if (self.m_inSystem) {
        self.m_deferred.push_back(Deferred{Op::Add, e, id, std::move(bytes)});
        return;
    }
    void* slot = self.m_world.AddRaw(e, id);
    if (!bytes.empty()) {
        std::memcpy(slot, bytes.data(), bytes.size());
    }
}

void ScriptHost::ComponentRemove(void* context, const VtEntity* entity, u32 component) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("Remove cannot be called inside ParallelEach");
    const Entity e = ToEntity(entity);
    if (!self.ValidComponent(component) || !self.m_world.IsAlive(e)) {
        return;
    }
    const auto id = static_cast<ComponentId>(component);
    if (self.m_inSystem) {
        self.m_deferred.push_back(Deferred{Op::Remove, e, id, {}});
    } else if (self.m_world.HasRaw(e, id)) {
        self.m_world.RemoveRaw(e, id);
    }
}

i32 ScriptHost::KeyDown(void* context, u32 key) {
    return Self(context).m_input.KeyDown(key) ? 1 : 0;
}

// ---- ABI 8: assets and game flow ----

namespace {
// A fixed buffer instead of std::string: no destructor may be skipped by an aborted parallel call.
std::string_view BoundedName(const char* name, char (&buffer)[512]) {
    const usize length = name != nullptr ? ::strnlen(name, sizeof(buffer) - 1) : 0;
    std::memcpy(buffer, name, length);
    buffer[length] = '\0';
    return std::string_view(buffer, length);
}
} // namespace

i32 ScriptHost::MeshFind(void* context, const char* name) {
    const AssetCatalog* catalog = Self(context).m_catalog;
    char buffer[512];
    if (catalog == nullptr || name == nullptr) {
        return -1;
    }
    const std::optional<u32> id = catalog->FindMesh(BoundedName(name, buffer));
    return id && *id <= 0x7fffffffu ? static_cast<i32>(*id) : -1;
}

i32 ScriptHost::MaterialFind(void* context, const char* name) {
    const AssetCatalog* catalog = Self(context).m_catalog;
    char buffer[512];
    if (catalog == nullptr || name == nullptr) {
        return -1;
    }
    const std::optional<u32> id = catalog->FindMaterial(BoundedName(name, buffer));
    return id && *id <= 0x7fffffffu ? static_cast<i32>(*id) : -1;
}

void ScriptHost::SceneReset(void* context) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("ResetScene cannot be called inside ParallelEach");
    self.m_resetRequested = true;
}

void ScriptHost::TimeScaleQuery(void* context, const f32* value, f32* out) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("SetTimeScale/TimeScale cannot be called inside ParallelEach");
    if (value != nullptr) {
        self.m_timeScale = std::isfinite(*value) ? std::clamp(*value, 0.0f, 100.0f) : 1.0f;
    }
    if (out != nullptr) {
        *out = self.m_timeScale;
    }
}

// ---- ABI 7: input ----

i32 ScriptHost::InputActionFind(void* context, const char* name) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("inputActionFind cannot be called inside ParallelEach");
    const std::string text = ModuleString(name, 64);
    if (text.empty()) {
        VT_LOG_ERROR("game: an input action needs a name");
        return -1;
    }
    for (usize i = 0; i < self.m_actions.size(); ++i) {
        if (self.m_actions[i] == text) {
            return static_cast<i32>(i);
        }
    }
    if (self.m_inputMap != nullptr && self.m_inputMap->Find(text) == nullptr) {
        VT_LOG_WARN("game: input action '{}' is not in the project's input map (Window > Input); it never fires", text);
    }
    self.m_actions.push_back(text);
    return static_cast<i32>(self.m_actions.size() - 1);
}

InputActionValue ScriptHost::EvaluateInputAction(usize action) const {
    if (action >= m_actions.size() || m_inputMap == nullptr) {
        return {};
    }
    const InputAction* a = m_inputMap->Find(m_actions[action]);
    return a != nullptr ? EvaluateAction(a->kind, a->bindings, m_input) : InputActionValue{};
}

namespace {
f32 Answer(bool down, bool pressed, bool released, f32 value, u32 what) {
    switch (what) {
    case VT_INPUT_DOWN: return down ? 1.0f : 0.0f;
    case VT_INPUT_PRESSED: return pressed ? 1.0f : 0.0f;
    case VT_INPUT_RELEASED: return released ? 1.0f : 0.0f;
    case VT_INPUT_VALUE: return value;
    default: return 0.0f;
    }
}
} // namespace

f32 ScriptHost::InputActionQuery(void* context, i32 action, u32 what) {
    if (action < 0) {
        return 0.0f;
    }
    const InputActionValue v = Self(context).EvaluateInputAction(static_cast<usize>(action));
    return Answer(v.down, v.pressed, v.released, v.value, what);
}

f32 ScriptHost::InputQuery(void* context, u32 source, u32 code, u32 what) {
    const InputState& input = Self(context).m_input;
    if (source == VT_INPUT_KEY) {
        const bool down = input.KeyDown(code);
        return Answer(down, input.KeyPressed(code), input.KeyReleased(code), down ? 1.0f : 0.0f, what);
    }
    if (source == VT_INPUT_MOUSE_BUTTON && code < kInputMouseButtons) {
        const auto b = static_cast<InputMouseButton>(code);
        const bool down = input.MouseDown(b);
        return Answer(down, input.MousePressed(b), input.MouseReleased(b), down ? 1.0f : 0.0f, what);
    }
    if (source == VT_INPUT_MOUSE_AXIS && code <= 2) {
        const InputBinding axis{InputSource::MouseAxis, code, 1.0f};
        const f32 value = EvaluateAction(InputActionKind::Axis, std::span<const InputBinding>(&axis, 1), input).value;
        return Answer(value != 0.0f, false, false, value, what);
    }
    return 0.0f;
}

void ScriptHost::InputMouse(void* context, f32* out) {
    if (out == nullptr) {
        return;
    }
    const ScriptHost& self = Self(context);
    out[0] = self.m_input.MousePosition().x;
    out[1] = self.m_input.MousePosition().y;
    out[2] = self.m_input.MouseInside() ? 1.0f : 0.0f;
    out[3] = self.m_pointerLocked ? 1.0f : 0.0f;
}

void ScriptHost::InputSetPointerLock(void* context, i32 locked) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("SetPointerLock cannot be called inside ParallelEach");
    self.m_pointerLockRequest = locked != 0;
}

// ---- ABI 4: curve queries (read-only; the library does not change while game code runs) ----

u32 ScriptHost::CurveFind(void* context, const char* name) {
    const GeometryLibrary* geometry = Self(context).m_geometry;
    if (geometry == nullptr || name == nullptr) {
        return 0;
    }
    // A fixed buffer instead of std::string: no destructor may be skipped by an aborted parallel call.
    char buffer[512];
    const usize length = ::strnlen(name, sizeof(buffer) - 1);
    std::memcpy(buffer, name, length);
    buffer[length] = '\0';
    return geometry->FindCurve(std::string_view(buffer, length)).value_or(0);
}

f32 ScriptHost::CurveLength(void* context, u32 curve) {
    const GeometryLibrary* geometry = Self(context).m_geometry;
    const CurveAsset* asset = geometry != nullptr ? geometry->Curve(curve) : nullptr;
    return asset != nullptr ? static_cast<f32>(asset->arcLength.Length()) : 0.0f;
}

i32 ScriptHost::CurveSample(void* context, u32 curve, f32 distance, f32* outPoint, f32* outTangent) {
    const GeometryLibrary* geometry = Self(context).m_geometry;
    const CurveAsset* asset = geometry != nullptr ? geometry->Curve(curve) : nullptr;
    if (asset == nullptr) {
        return 0;
    }
    const f64 length = asset->arcLength.Length();
    f64 d = static_cast<f64>(distance);
    if (asset->nurbs.periodic && length > 0.0) {
        d = std::fmod(d, length);
        d = d < 0.0 ? d + length : d;
    }
    const vt::CurveSample sample = EvaluateCurve(asset->nurbs, asset->arcLength.ParameterAt(asset->nurbs, d), 1);
    if (outPoint != nullptr) {
        for (int i = 0; i < 3; ++i) {
            outPoint[i] = static_cast<f32>(sample.position[i]);
        }
    }
    if (outTangent != nullptr) {
        const f64 speed = glm::length(sample.d1);
        const glm::dvec3 tangent = speed > 1e-12 ? sample.d1 / speed : glm::dvec3(0.0, 0.0, 1.0);
        for (int i = 0; i < 3; ++i) {
            outTangent[i] = static_cast<f32>(tangent[i]);
        }
    }
    return 1;
}

i32 ScriptHost::CurveClosest(void* context, u32 curve, const f32* point, f32* outPoint, f32* outDistance) {
    const GeometryLibrary* geometry = Self(context).m_geometry;
    const CurveAsset* asset = geometry != nullptr ? geometry->Curve(curve) : nullptr;
    if (asset == nullptr || point == nullptr) {
        return 0;
    }
    const ClosestPoint closest = FindClosestPoint(asset->nurbs, glm::dvec3(point[0], point[1], point[2]));
    if (outPoint != nullptr) {
        for (int i = 0; i < 3; ++i) {
            outPoint[i] = static_cast<f32>(closest.position[i]);
        }
    }
    if (outDistance != nullptr) {
        *outDistance = static_cast<f32>(asset->arcLength.DistanceAt(asset->nurbs, closest.t));
    }
    return 1;
}

void ScriptHost::ApplyDeferred() {
    std::vector<Deferred> pending;
    pending.swap(m_deferred);
    std::optional<SceneHierarchy> hierarchy; // built for the first copy, rebuilt after each (copies add nodes)
    for (Deferred& item : pending) {
        if (item.op == Op::Clone) {
            if (m_world.IsAlive(item.entity) && m_world.IsAlive(item.source)) {
                hierarchy.emplace();
                hierarchy->Build(m_world);
                CopySubtree(m_world, *hierarchy, item.source, item.entity);
            }
            continue;
        }
        if (!m_world.IsAlive(item.entity) ||
            (item.op != Op::Destroy && !m_world.Registry().IsRegistered(item.component))) {
            continue;
        }
        switch (item.op) {
        case Op::Destroy:
            m_world.Destroy(item.entity);
            break;
        case Op::Add: {
            void* slot = m_world.AddRaw(item.entity, item.component);
            if (!item.value.empty()) {
                std::memcpy(slot, item.value.data(), item.value.size());
            }
            break;
        }
        case Op::Remove:
            if (m_world.HasRaw(item.entity, item.component)) {
                m_world.RemoveRaw(item.entity, item.component);
            }
            break;
        case Op::Clone:
            break; // handled above
        }
    }
}

bool ScriptHost::RunPhase(u32 phase, const VtFrame& frame, std::string& error) {
    m_frame = frame;
    const u32 framePointer = static_cast<u32>(reinterpret_cast<uintptr_t>(&m_frame));
    for (usize i = 0; i < m_systems.size(); ++i) {
        const System system = m_systems[i]; // copy: the list must not be touched during the call
        if (system.phase != phase) {
            continue;
        }
        m_inSystem = true;
        std::string reason;
        const bool ok = ModuleLoader::CallFunction(system.function, system.user, framePointer, reason);
        m_inSystem = false;
        for (Query& query : m_queries) {
            query.active = false; // a system that forgot queryEnd (or trapped) must not leak its query
        }
        ApplyDeferred();
        if (!ok) {
            error = Format("system '{}': {}", system.name, reason);
            return false;
        }
    }
    return true;
}

void ScriptHost::ClearRegistrations() {
    m_actions.clear();
    m_systems.clear();
    m_deferred.clear();
    m_queries.clear();
    if (m_components.empty()) {
        return;
    }
    std::vector<Entity> entities;
    m_world.ForEachEntity([&entities](Entity e) { entities.push_back(e); });
    for (const ComponentId id : m_components) {
        for (const Entity e : entities) {
            if (m_world.HasRaw(e, id)) {
                m_world.RemoveRaw(e, id);
            }
        }
    }
    m_world.ReleaseEmptyArchetypes();
    for (const ComponentId id : m_components) {
        if (!m_world.UsesComponent(id)) {
            m_world.Registry().Unregister(id);
        } else {
            VT_LOG_ERROR("game: component '{}' is still in use and stays registered", m_world.Registry().Info(id).name);
        }
    }
    m_components.clear();
}

// ---- ABI 5: physics (main thread only: the simulation is not thread-safe for writes) ----

namespace {
glm::vec3 ReadVec3(const f32* v) { return {v[0], v[1], v[2]}; }
void WriteVec3(f32* out, const glm::vec3& v) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}
} // namespace

i32 ScriptHost::PhysicsRaycast(void* context, const f32* origin, const f32* direction, f32 maxDistance, VtRayHit* out) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("physicsRaycast is not allowed inside a parallel query");
    if (self.m_physics == nullptr || origin == nullptr || direction == nullptr || out == nullptr) {
        return 0;
    }
    const std::optional<RayHit> hit = self.m_physics->Raycast(ReadVec3(origin), ReadVec3(direction), maxDistance);
    if (!hit) {
        return 0;
    }
    out->entity = {hit->entity.index, hit->entity.generation};
    WriteVec3(out->point, hit->point);
    WriteVec3(out->normal, hit->normal);
    out->distance = hit->distance;
    return 1;
}

i32 ScriptHost::BodyApply(void* context, const VtEntity* entity, u32 what, const f32* value) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("bodyApply is not allowed inside a parallel query");
    if (self.m_physics == nullptr || entity == nullptr || value == nullptr) {
        return 0;
    }
    const Entity e{entity->index, entity->generation};
    const glm::vec3 v = ReadVec3(value);
    switch (what) {
    case VT_BODY_FORCE: return self.m_physics->AddForce(e, v) ? 1 : 0;
    case VT_BODY_TORQUE: return self.m_physics->AddTorque(e, v) ? 1 : 0;
    case VT_BODY_IMPULSE: return self.m_physics->AddImpulse(e, v) ? 1 : 0;
    case VT_BODY_LINEAR_VELOCITY: return self.m_physics->SetLinearVelocity(e, v) ? 1 : 0;
    case VT_BODY_ANGULAR_VELOCITY: return self.m_physics->SetAngularVelocity(e, v) ? 1 : 0;
    default: return 0;
    }
}

i32 ScriptHost::BodyVelocity(void* context, const VtEntity* entity, f32* outLinear, f32* outAngular) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("bodyVelocity is not allowed inside a parallel query");
    if (self.m_physics == nullptr || entity == nullptr) {
        return 0;
    }
    const Entity e{entity->index, entity->generation};
    const std::optional<glm::vec3> linear = self.m_physics->LinearVelocity(e);
    if (!linear) {
        return 0;
    }
    if (outLinear != nullptr) {
        WriteVec3(outLinear, *linear);
    }
    if (outAngular != nullptr) {
        WriteVec3(outAngular, self.m_physics->AngularVelocity(e).value_or(glm::vec3(0.0f)));
    }
    return 1;
}

u32 ScriptHost::PhysicsContacts(void* context, u32 first, VtContact* out, u32 capacity) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("physicsContacts is not allowed inside a parallel query");
    if (self.m_physics == nullptr) {
        return 0;
    }
    const std::span<const ContactEvent> contacts = self.m_physics->Contacts();
    for (u32 i = 0; out != nullptr && i < capacity && first + i < contacts.size(); ++i) {
        const ContactEvent& c = contacts[first + i];
        VtContact& o = out[i];
        o.kind = static_cast<u32>(c.kind);
        o.a = {c.a.index, c.a.generation};
        o.b = {c.b.index, c.b.generation};
        WriteVec3(o.point, c.point);
        WriteVec3(o.normal, c.normal);
    }
    return static_cast<u32>(contacts.size());
}

void ScriptHost::PhysicsGravity(void* context, const f32* value, f32* out) {
    ScriptHost& self = Self(context);
    self.RefuseInParallel("physicsGravity is not allowed inside a parallel query");
    if (self.m_physics == nullptr) {
        if (out != nullptr) {
            WriteVec3(out, glm::vec3(0.0f));
        }
        return;
    }
    if (value != nullptr) {
        self.m_physics->SetGravity(ReadVec3(value));
    }
    if (out != nullptr) {
        WriteVec3(out, self.m_physics->Gravity());
    }
}

// ---- ABI 6: animation clips (read-only; the library does not change while game code runs) ----

u32 ScriptHost::AnimationFind(void* context, const char* name) {
    const AnimationLibrary* animations = Self(context).m_animations;
    if (animations == nullptr || name == nullptr) {
        return 0;
    }
    char buffer[512]; // no std::string: see CurveFind
    const usize length = ::strnlen(name, sizeof(buffer) - 1);
    std::memcpy(buffer, name, length);
    buffer[length] = '\0';
    return animations->Find(std::string_view(buffer, length)).value_or(0);
}

f32 ScriptHost::AnimationDuration(void* context, u32 clip) {
    const AnimationLibrary* animations = Self(context).m_animations;
    const AnimationAsset* asset = animations != nullptr ? animations->Get(clip) : nullptr;
    return asset != nullptr ? asset->clip.duration : 0.0f;
}

} // namespace vt
