#pragma once

// C ABI between the engine and a user module (a relocatable WebAssembly side module).
// This header is compiled into both sides (engine: module/ModuleAbi.h includes it), so it must stay plain
// C-compatible and stable within a major version: add fields only at the end and bump VT_MODULE_ABI_VERSION.
//
// A module exports (extern "C"):
//   int32_t vt_module_register(const VtModuleHost* host);  // required; non-negative = success
//   void    vt_module_shutdown(void);                        // optional; called before unloading
// Engine services are reached through the function pointers in VtModuleHost (direct call_indirect
// through the shared function table; no JavaScript in between). Module and engine share one linear
// memory, so component data is read and written in place through the pointers the host returns.
//
// Version history: 1 = log only (M1 prototype); 2 = components, systems, queries, entities, input (M5);
// 3 = parallel queries (the module runs on the engine's worker threads too); 4 = curve queries;
// 5 = physics (raycasts, forces, velocities, contacts, gravity); 6 = animation clips; 7 = input actions, keyboard and
// mouse queries, pointer lock; 8 = entity copies, mesh and material lookup, scene reset, time scale.

#include <stdint.h>

#define VT_MODULE_ABI_VERSION 8u

#ifdef __cplusplus
#define VT_MODULE_EXPORT extern "C" __attribute__((used, visibility("default")))
extern "C" {
#else
#define VT_MODULE_EXPORT __attribute__((used, visibility("default")))
#endif

// An entity handle (same layout as vt::Entity). generation 0 = null.
typedef struct VtEntity {
    uint32_t index;
    uint32_t generation;
} VtEntity;

// Field types; the numbers match vt::FieldType.
enum {
    VT_FIELD_BOOL = 1,
    VT_FIELD_I32 = 2,
    VT_FIELD_U32 = 3,
    VT_FIELD_F32 = 4,
    VT_FIELD_F64 = 5,
    VT_FIELD_VEC2 = 6,
    VT_FIELD_VEC3 = 7,
    VT_FIELD_VEC4 = 8,
    VT_FIELD_QUAT = 9,
    VT_FIELD_MAT4 = 10,
    VT_FIELD_ENTITY = 11,
    VT_FIELD_STRING = 12
};

// Field flags (inspector hints).
enum { VT_FIELD_RANGE = 1, VT_FIELD_HIDDEN = 2, VT_FIELD_READ_ONLY = 4, VT_FIELD_COLOR = 8 };

typedef struct VtFieldDesc {
    const char* name;
    uint32_t type;
    uint32_t offset;
    uint32_t size;
    uint32_t flags;
    float rangeMin;
    float rangeMax;
    const char* enumNames; // "A\0B\0C\0" (ends with an empty name), or null
} VtFieldDesc;

typedef struct VtComponentDesc {
    const char* name; // unique, e.g. "game::Bob"
    uint32_t version;
    uint32_t size;
    uint32_t alignment;
    uint32_t fieldCount;
    const VtFieldDesc* fields;
    const void* defaults; // size bytes (the default-constructed value), or null for zeros
} VtComponentDesc;

// System phases.
enum {
    VT_PHASE_START = 0,      // once when the game starts (Play)
    VT_PHASE_UPDATE = 1,     // every frame
    VT_PHASE_LATE_UPDATE = 2 // every frame, after all Update systems
};

typedef struct VtFrame {
    double time;      // seconds since the game started
    float deltaTime;  // seconds since the previous frame (clamped)
    uint32_t frame;   // frame number since the game started
    // ABI 8: deltaTime is scaled by the time scale (timeScale); this one is not (menus while paused).
    float unscaledDeltaTime;
} VtFrame;

typedef void (*VtSystemFn)(void* user, const VtFrame* frame);

#define VT_QUERY_MAX_COMPONENTS 8u

// One chunk of a query: `count` entities and one column per queried component (in query order).
typedef struct VtChunk {
    uint32_t count;
    const VtEntity* entities;
    void* columns[VT_QUERY_MAX_COMPONENTS];
} VtChunk;

// Called for one chunk of a parallel query (possibly on several threads at once).
typedef void (*VtChunkFn)(void* user, const VtChunk* chunk);

// ABI 5: the closest hit of a raycast.
typedef struct VtRayHit {
    VtEntity entity;
    float point[3];
    float normal[3];
    float distance;
} VtRayHit;

// ABI 5: two bodies started (kind 0) or stopped (kind 1) touching; point and normal (from a to b) for kind 0.
typedef struct VtContact {
    uint32_t kind;
    VtEntity a;
    VtEntity b;
    float point[3];
    float normal[3];
} VtContact;

// ABI 5: what bodyApply does with its vector.
enum {
    VT_BODY_FORCE = 0,           // during the next physics step
    VT_BODY_TORQUE = 1,          // during the next physics step
    VT_BODY_IMPULSE = 2,         // at once
    VT_BODY_LINEAR_VELOCITY = 3, // sets it
    VT_BODY_ANGULAR_VELOCITY = 4 // sets it (radians per second about each axis)
};

// ABI 7: input (docs/Architecture.md 11.6).
// Sources: VT_INPUT_KEY (code: KeyboardEvent.keyCode), VT_INPUT_MOUSE_BUTTON (0 left, 1 right, 2 middle),
// VT_INPUT_MOUSE_AXIS (0 x, 1 y, 2 wheel).
enum { VT_INPUT_KEY = 0, VT_INPUT_MOUSE_BUTTON = 1, VT_INPUT_MOUSE_AXIS = 2 };
enum { VT_INPUT_DOWN = 0, VT_INPUT_PRESSED = 1, VT_INPUT_RELEASED = 2, VT_INPUT_VALUE = 3 };

typedef struct VtModuleHost {
    uint32_t abiVersion;
    void* context; // passed back to every host function
    void (*log)(void* context, int32_t level, const char* message); // level: 0 trace .. 4 error

    // ---- ABI 2 ----
    // Components: returns the id (>= 0) or -1 (the reason is logged).
    int32_t (*componentRegister)(void* context, const VtComponentDesc* desc);
    // Id of a component by name (engine components: "vt::LocalTransform", "vt::Name", ...), or -1.
    int32_t (*componentFind)(void* context, const char* name);
    // Systems run in registration order within their phase. Returns 0 on success.
    int32_t (*systemRegister)(void* context, const char* name, uint32_t phase, VtSystemFn function, void* user);

    // Queries: every entity that has all `count` components. Bit i of writeMask = component i is written
    // (marks it changed). Returns a query id (0 = invalid); iterate with queryNext until it returns 0, then
    // call queryEnd. Structural changes requested meanwhile are applied when the system returns.
    uint32_t (*queryBegin)(void* context, const uint32_t* components, uint32_t count, uint32_t writeMask);
    int32_t (*queryNext)(void* context, uint32_t query, VtChunk* chunk);
    void (*queryEnd)(void* context, uint32_t query);

    // Entities. Destroy, add and remove are deferred while a system runs (applied when it returns).
    void (*entityCreate)(void* context, VtEntity* out);
    void (*entityDestroy)(void* context, const VtEntity* entity);
    int32_t (*entityAlive)(void* context, const VtEntity* entity);
    // Pointer to the entity's component (null if it has none). write != 0 marks it changed. Valid until the
    // current system returns.
    void* (*componentGet)(void* context, const VtEntity* entity, uint32_t component, int32_t write);
    // value: the initial value (size bytes) or null for the component's default.
    void (*componentAdd)(void* context, const VtEntity* entity, uint32_t component, const void* value);
    void (*componentRemove)(void* context, const VtEntity* entity, uint32_t component);

    // Input: key codes are the browser's KeyboardEvent.keyCode values (A = 65, Space = 32, Left = 37, ...).
    int32_t (*keyDown)(void* context, uint32_t key);

    // ---- ABI 3 ----
    // Calls fn(user, chunk) for every chunk of the query (arguments as for queryBegin), spread over the
    // engine's worker threads, and returns when every call has finished. Inside fn only log, keyDown, (ABI 4)
    // the curve queries, (ABI 6) the animation queries and (ABI 7) the input queries may be called; any other
    // host function, or a trap in one of the calls, ends the calling system with an error. Returns the number of chunks.
    uint32_t (*queryParallel)(void* context, const uint32_t* components, uint32_t count, uint32_t writeMask,
                              VtChunkFn fn, void* user);

    // ---- ABI 4 ----
    // Curves, by the id that vt::CurveRenderer::curve, vt::CurveSweep::curve and vt::PathFollower::curve hold,
    // evaluated in the curve's own space (double precision on the engine side). Allowed inside parallel calls.
    // The id of the curve asset with this name (a project path such as "assets/curves/Path.vtcurve"), 0 if none.
    uint32_t (*curveFind)(void* context, const char* name);
    // Arc length; 0 if the curve does not exist.
    float (*curveLength)(void* context, uint32_t curve);
    // The point and the unit tangent at an arc-length distance from the start (clamped to the curve; wrapped
    // around a closed curve). outPoint and outTangent: 3 floats each (either may be null). Returns 0 if the
    // curve does not exist.
    int32_t (*curveSample)(void* context, uint32_t curve, float distance, float* outPoint, float* outTangent);
    // The curve point closest to point (3 floats): writes it (3 floats) and its arc-length distance. Returns 0 if
    // the curve does not exist.
    int32_t (*curveClosest)(void* context, uint32_t curve, const float* point, float* outPoint, float* outDistance);

    // ---- ABI 5 ----
    // Physics (docs/Architecture.md 6.4), on the game's rigid bodies (entities with vt::Collider). Not allowed
    // inside parallel calls. Without a running simulation every call answers "nothing".
    // The closest non-trigger body along the ray (origin, direction: 3 floats). Returns 1 and fills out on a hit.
    int32_t (*physicsRaycast)(void* context, const float* origin, const float* direction, float maxDistance,
                              VtRayHit* out);
    // Applies value (3 floats) as `what` (VT_BODY_*) to the entity's dynamic body. Returns 0 if it has none.
    int32_t (*bodyApply)(void* context, const VtEntity* entity, uint32_t what, const float* value);
    // The body's velocities (3 floats each; either may be null). Returns 0 if the entity has no body.
    int32_t (*bodyVelocity)(void* context, const VtEntity* entity, float* outLinear, float* outAngular);
    // Contacts of the last physics update: copies up to capacity of them, starting at `first`, and returns how
    // many there are in all.
    uint32_t (*physicsContacts)(void* context, uint32_t first, VtContact* out, uint32_t capacity);
    // Gravity (3 floats): sets it if value is not null, then writes the current one to out if not null.
    void (*physicsGravity)(void* context, const float* value, float* out);

    // ---- ABI 6 ----
    // Animation clips (docs/Architecture.md 5.8), by the id that vt::Animator::clip holds. Read-only; allowed
    // inside parallel calls.
    // The id of the clip asset with this name (a project path such as "assets/animations/Door.vtanim"), 0 if none.
    uint32_t (*animationFind)(void* context, const char* name);
    // The clip's duration in seconds; 0 if the clip does not exist.
    float (*animationDuration)(void* context, uint32_t clip);

    // ---- ABI 7 ----
    // Input actions are described in the project's input map (settings/input.vtinput, the editor's Input panel).
    // inputActionFind, while the module registers, returns the id (>= 0) of the action with this name, or -1;
    // the same name gives the same id. An action missing from the map never fires (it may be added later). The
    // queries are allowed inside parallel calls.
    int32_t (*inputActionFind)(void* context, const char* name);
    // what: VT_INPUT_DOWN / PRESSED / RELEASED (1 or 0) or VT_INPUT_VALUE (button 0..1; axis: the sum).
    float (*inputAction)(void* context, int32_t action, uint32_t what);
    // One key, mouse button or mouse axis directly (source and code as in VtInputBinding). For an axis, VALUE is the
    // movement this frame (pixels; wheel notches).
    float (*inputQuery)(void* context, uint32_t source, uint32_t code, uint32_t what);
    // out: 4 floats: pointer x, y (pixels from the game screen's top left), inside the screen (0/1), locked (0/1).
    void (*inputMouse)(void* context, float* out);
    // Hides the pointer and keeps reporting its movement (first-person cameras); Escape always releases it.
    void (*inputSetPointerLock)(void* context, int32_t locked);
    // ---- ABI 8 ----
    // Copies the entity with all its components and all its descendants (Parent references inside the copy point
    // to the copies; the copy keeps the original's parent). out receives the copy's root at once; inside a system
    // its components and descendants appear when the system returns. Returns 0 if source is not alive.
    int32_t (*entityClone)(void* context, const VtEntity* source, VtEntity* out);
    // The id of the mesh or material with this name as the editor lists it ("Cube", "Sphere", a model part, a
    // material asset), for vt::MeshRenderer; -1 if there is none. Allowed inside parallel calls.
    int32_t (*meshFind)(void* context, const char* name);
    int32_t (*materialFind)(void* context, const char* name);
    // After this frame's systems, puts the scene back as it was when the game started (entities, components,
    // physics bodies, gravity, time scale), then runs the Start systems again. The module and its globals stay.
    void (*sceneReset)(void* context);
    // The game's time scale: physics, animation, path followers, spin, particles and VtFrame.deltaTime run at
    // this rate (0 pauses the world; game UI and input keep working). Sets it if value is not null (clamped to
    // 0..100), then writes the current one to out if not null. It is 1 when the game starts or resets.
    void (*timeScale)(void* context, const float* value, float* out);
} VtModuleHost;

#ifdef __cplusplus
}
#endif
