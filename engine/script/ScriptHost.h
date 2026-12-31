#pragma once

// The engine side of the module ABI (module/ModuleAbi.h, Architecture 11.1): one VtModuleHost whose
// functions act on a World. It keeps track of what the loaded module registered (components, systems), so
// that everything can be taken back when the module is unloaded, and runs the module's systems.
//
// Structural changes (destroy, add, remove) requested while a system runs are deferred until it returns,
// so the chunks a query hands out stay valid for the whole system call.
//
// Parallel queries (ABI 3) spread a query's chunks over the job system's workers; the module is instantiated
// on every worker (ModuleLoader with the same JobSystem). Inside a parallel call only log, keyDown, the curve,
// animation, input, mesh and material queries are allowed (not the physics calls); any other host function ends
// the call with an error.
//
// Game flow (ABI 8): the module may ask for a scene reset and set a time scale; the application reads both
// (TakeSceneResetRequest, TimeScale) and applies them to the world, the physics and the other systems.

#include <atomic>
#include <bitset>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "animation/AnimationLibrary.h"
#include "asset/AssetCatalog.h"
#include "core/jobs/JobSystem.h"
#include "ecs/World.h"
#include "geometry/curves/GeometryLibrary.h"
#include "input/InputActions.h"
#include "input/InputState.h"
#include "module/ModuleAbi.h"
#include "module/ModuleLoader.h"
#include "physics/IPhysicsWorld.h"

namespace vt {

class ScriptHost {
public:
    struct System {
        std::string name;
        u32 phase = VT_PHASE_UPDATE;
        u32 function = 0; // function-table index in the module
        u32 user = 0;     // pointer passed back to the function
    };

    struct ParallelStats {
        u64 queries = 0;
        u64 chunks = 0;
        u64 chunksOnWorkers = 0; // chunks a worker thread ran (the rest ran on the calling thread)
    };

    // `jobs` (optional): runs parallel queries on its workers; without it they run on the calling thread.
    explicit ScriptHost(World& world, JobSystem* jobs = nullptr);
    ~ScriptHost();
    VT_NON_COPYABLE(ScriptHost);

    World& GetWorld() { return m_world; }
    // The table handed to the module; stays at the same address for the host's lifetime.
    const VtModuleHost& Host() const { return m_host; }

    const std::vector<ComponentId>& Components() const { return m_components; }
    const std::vector<System>& Systems() const { return m_systems; }

    // Runs the systems of `phase` in registration order. A trap stops the remaining systems of the call and
    // returns false with "system '<name>': <reason>".
    bool RunPhase(u32 phase, const VtFrame& frame, std::string& error);

    // Takes back every registration: removes the module's components from all entities, unregisters them and
    // forgets the systems. Call before the module is unloaded.
    void ClearRegistrations();

    // The curves the module may query (ABI 4); null: every curve query answers "no such curve".
    void SetGeometry(const GeometryLibrary* geometry) { m_geometry = geometry; }
    // The running simulation (ABI 5); null while the game is not running: physics calls answer "nothing".
    void SetPhysics(IPhysicsWorld* physics) { m_physics = physics; }
    // The animation clips (ABI 6 queries); null answers "no clip".
    void SetAnimations(const AnimationLibrary* animations) { m_animations = animations; }
    // Mesh and material names (ABI 8 lookups); null answers "none".
    void SetCatalog(const AssetCatalog* catalog) { m_catalog = catalog; }

    // Game flow (ABI 8). The time scale the module set (1 unless it changed it); the application scales the
    // world's delta with it.
    f32 TimeScale() const { return m_timeScale; }
    // True once after the module asked for a scene reset; the application restores the scene and restarts play.
    bool TakeSceneResetRequest() { return std::exchange(m_resetRequested, false); }
    // Time scale 1, no reset pending: a fresh start (Play, reset).
    void ResetGameFlow() {
        m_timeScale = 1.0f;
        m_resetRequested = false;
    }

    // Keyboard and mouse of the running game (ABI 7; keyDown since ABI 2). The application feeds it and calls
    // EndInputFrame after the game's systems.
    InputState& Input() { return m_input; }
    const InputState& Input() const { return m_input; }
    void SetKeyDown(u32 key, bool down) { m_input.SetKey(key, down); }
    void ClearKeys() { m_input.Clear(); }
    void EndInputFrame() { m_input.EndFrame(); }
    // The action names the module asked for, by id (taken back with the other registrations).
    const std::vector<std::string>& InputActions() const { return m_actions; }
    // The project's input map (null: no action fires). Must outlive the host or be reset.
    void SetInputMap(const InputMap* map) { m_inputMap = map; }
    InputActionValue EvaluateInputAction(usize action) const;
    // Pointer lock: the module's latest request (consumed by the application), and whether it is locked now.
    std::optional<bool> TakePointerLockRequest() { return std::exchange(m_pointerLockRequest, std::nullopt); }
    void SetPointerLocked(bool locked) { m_pointerLocked = locked; }

    ParallelStats Parallel() const {
        return {m_parallelQueries, m_parallelChunks, m_chunksOnWorkers.load(std::memory_order_relaxed)};
    }

private:
    struct Query {
        std::vector<VtChunk> chunks;
        usize next = 0;
        bool active = false;
    };
    enum class Op : u8 { Destroy, Add, Remove, Clone };
    struct Deferred {
        Op op;
        Entity entity; // Clone: the copy's root (created, still empty)
        ComponentId component;
        std::vector<u8> value; // Add: initial value (empty = default)
        Entity source{};       // Clone: the entity copied
    };

    static ScriptHost& Self(void* context) { return *static_cast<ScriptHost*>(context); }
    static void Log(void* context, i32 level, const char* message);
    static i32 ComponentRegister(void* context, const VtComponentDesc* desc);
    static i32 ComponentFind(void* context, const char* name);
    static i32 SystemRegister(void* context, const char* name, u32 phase, VtSystemFn function, void* user);
    static u32 QueryBegin(void* context, const u32* components, u32 count, u32 writeMask);
    static i32 QueryNext(void* context, u32 query, VtChunk* chunk);
    static void QueryEnd(void* context, u32 query);
    static void EntityCreate(void* context, VtEntity* out);
    static void EntityDestroy(void* context, const VtEntity* entity);
    static i32 EntityAlive(void* context, const VtEntity* entity);
    static void* ComponentGet(void* context, const VtEntity* entity, u32 component, i32 write);
    static void ComponentAdd(void* context, const VtEntity* entity, u32 component, const void* value);
    static void ComponentRemove(void* context, const VtEntity* entity, u32 component);
    static i32 KeyDown(void* context, u32 key);
    static u32 QueryParallel(void* context, const u32* components, u32 count, u32 writeMask, VtChunkFn fn,
                             void* user);
    static u32 CurveFind(void* context, const char* name);
    static u32 AnimationFind(void* context, const char* name);
    static f32 AnimationDuration(void* context, u32 clip);
    static f32 CurveLength(void* context, u32 curve);
    static i32 CurveSample(void* context, u32 curve, f32 distance, f32* outPoint, f32* outTangent);
    static i32 CurveClosest(void* context, u32 curve, const f32* point, f32* outPoint, f32* outDistance);
    static i32 PhysicsRaycast(void* context, const f32* origin, const f32* direction, f32 maxDistance, VtRayHit* out);
    static i32 BodyApply(void* context, const VtEntity* entity, u32 what, const f32* value);
    static i32 BodyVelocity(void* context, const VtEntity* entity, f32* outLinear, f32* outAngular);
    static u32 PhysicsContacts(void* context, u32 first, VtContact* out, u32 capacity);
    static void PhysicsGravity(void* context, const f32* value, f32* out);
    static i32 InputActionFind(void* context, const char* name);
    static f32 InputActionQuery(void* context, i32 action, u32 what);
    static f32 InputQuery(void* context, u32 source, u32 code, u32 what);
    static void InputMouse(void* context, f32* out);
    static void InputSetPointerLock(void* context, i32 locked);
    static i32 EntityClone(void* context, const VtEntity* source, VtEntity* out);
    static i32 MeshFind(void* context, const char* name);
    static i32 MaterialFind(void* context, const char* name);
    static void SceneReset(void* context);
    static void TimeScaleQuery(void* context, const f32* value, f32* out);

    bool ValidComponent(u32 component) const;
    // The chunks of every entity with all `count` components; columns in `writeMask` are marked changed.
    bool CollectChunks(const u32* components, u32 count, u32 writeMask, std::vector<VtChunk>& out);
    // Runs fn over m_parallel; false (with m_parallelError) if a call failed.
    bool RunParallel(u32 fn, u32 user);
    // Host functions that are not allowed inside a parallel call end it (they must hold no objects with
    // destructors when they call this).
    void RefuseInParallel(const char* message) const {
        if (m_inParallel.load(std::memory_order_relaxed)) {
            ModuleLoader::AbortModuleCall(message);
        }
    }
    void ApplyDeferred();

    World& m_world;
    JobSystem* m_jobs;
    const GeometryLibrary* m_geometry = nullptr;
    IPhysicsWorld* m_physics = nullptr;
    const AnimationLibrary* m_animations = nullptr;
    const AssetCatalog* m_catalog = nullptr;
    f32 m_timeScale = 1.0f;
    bool m_resetRequested = false;
    VtModuleHost m_host{};
    VtFrame m_frame{}; // in engine memory (shared with the module), passed to systems
    std::vector<ComponentId> m_components;
    std::vector<System> m_systems;
    std::vector<Query> m_queries;
    std::vector<Deferred> m_deferred;
    bool m_inSystem = false;
    InputState m_input;
    std::vector<std::string> m_actions;
    const InputMap* m_inputMap = nullptr;
    std::optional<bool> m_pointerLockRequest;
    bool m_pointerLocked = false;
    // Parallel query in progress.
    std::atomic<bool> m_inParallel{false};
    std::vector<VtChunk> m_parallel;
    std::mutex m_parallelMutex;
    std::string m_parallelError; // first failure of the current parallel query
    u64 m_parallelQueries = 0;
    u64 m_parallelChunks = 0;
    std::atomic<u64> m_chunksOnWorkers{0};
};

} // namespace vt
