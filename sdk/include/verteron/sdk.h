#pragma once

// Verteron game SDK: the C++ API for game code (Architecture 11.1). Header-only on top of the module ABI
// (verteron/abi.h); a game module is built as a relocatable WebAssembly side module and loaded by the
// engine (hot reload in the editor). Example:
//
//   #include <verteron/sdk.h>
//
//   struct Bob {
//       float height = 0.5f;
//       float speed = 2.0f;
//   };
//   VT_COMPONENT(Bob, 1, VT_FIELD(height, vt::Range(0.f, 5.f)), VT_FIELD(speed, vt::Range(0.f, 10.f)));
//
//   static void BobSystem(vt::SystemContext& ctx) {
//       ctx.Each<vt::LocalTransform, const Bob>([&](vt::LocalTransform& t, const Bob& bob) {
//           t.position.y = bob.height * vt::Sin(ctx.Time() * bob.speed);
//       });
//   }
//
//   VT_GAME_MODULE(game) {
//       game.Component<Bob>();
//       game.System("Bob", vt::Phase::Update, BobSystem);
//   }
//
// Rules (checked when the code is built): components are plain data (no pointers into the module, no
// virtual functions, no constructors with side effects); no exceptions, RTTI, threads, thread_local or
// inline assembly. The C++ standard library headers can be used as long as they need no library code
// beyond memory, string and math functions.

#include <stddef.h>
#include <stdint.h>

#include "verteron/abi.h"

#define VT_SDK_VERSION_MAJOR 0
#define VT_SDK_VERSION_MINOR 8
#define VT_SDK_VERSION_PATCH 1

namespace vt {

// ------------------------------------------------------------------------------------------------
// Math
// ------------------------------------------------------------------------------------------------

inline float Sin(float x) { return __builtin_sinf(x); }
inline float Cos(float x) { return __builtin_cosf(x); }
inline float Tan(float x) { return __builtin_tanf(x); }
inline float Atan2(float y, float x) { return __builtin_atan2f(y, x); }
inline float Sqrt(float x) { return __builtin_sqrtf(x); }
inline float Abs(float x) { return __builtin_fabsf(x); }
inline float Floor(float x) { return __builtin_floorf(x); }
inline float Min(float a, float b) { return a < b ? a : b; }
inline float Max(float a, float b) { return a > b ? a : b; }
inline float Clamp(float x, float lo, float hi) { return Min(Max(x, lo), hi); }
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
constexpr float kPi = 3.14159265358979323846f;

struct vec2 {
    float x = 0.0f, y = 0.0f;
};
struct vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    constexpr vec3() = default;
    constexpr vec3(float a, float b, float c) : x(a), y(b), z(c) {}
    constexpr explicit vec3(float s) : x(s), y(s), z(s) {}
    constexpr vec3 operator+(vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr vec3 operator-(vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr vec3 operator-() const { return {-x, -y, -z}; }
    constexpr vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    constexpr vec3 operator*(vec3 o) const { return {x * o.x, y * o.y, z * o.z}; }
    constexpr vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    vec3& operator+=(vec3 o) { return *this = *this + o; }
    vec3& operator-=(vec3 o) { return *this = *this - o; }
    vec3& operator*=(float s) { return *this = *this * s; }
};
struct vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};
constexpr vec3 operator*(float s, vec3 v) { return v * s; }
constexpr float Dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr vec3 Cross(vec3 a, vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Length(vec3 v) { return Sqrt(Dot(v, v)); }
inline vec3 Normalize(vec3 v) {
    const float length = Length(v);
    return length > 0.0f ? v / length : vec3{};
}

// Rotation quaternion (memory order x, y, z, w, like the engine).
struct quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    constexpr quat operator*(quat o) const {
        return {w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x,
                w * o.z + x * o.y - y * o.x + z * o.w, w * o.w - x * o.x - y * o.y - z * o.z};
    }
    // Rotates a vector.
    constexpr vec3 operator*(vec3 v) const {
        const vec3 u{x, y, z};
        const vec3 t = Cross(u, v) * 2.0f;
        return v + t * w + Cross(u, t);
    }
};
inline quat AngleAxis(float radians, vec3 axis) {
    const vec3 n = Normalize(axis);
    const float s = Sin(radians * 0.5f);
    return {n.x * s, n.y * s, n.z * s, Cos(radians * 0.5f)};
}
inline quat Normalize(quat q) {
    const float length = Sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return length > 0.0f ? quat{q.x / length, q.y / length, q.z / length, q.w / length} : quat{};
}
// The rotation that turns -Z towards `forward` with +Y as close to `up` as possible (cameras, vehicles).
inline quat LookRotation(vec3 forward, vec3 up) {
    const vec3 z = Normalize(-forward);
    vec3 x = Normalize(Cross(up, z));
    if (Dot(x, x) == 0.0f) {
        x = Normalize(Cross(vec3(0.0f, 0.0f, 1.0f), z)); // forward along up: any perpendicular will do
    }
    const vec3 y = Cross(z, x);
    // Quaternion of the rotation matrix with columns x, y, z.
    const float trace = x.x + y.y + z.z;
    quat q;
    if (trace > 0.0f) {
        const float s = Sqrt(trace + 1.0f) * 2.0f;
        q = {(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, 0.25f * s};
    } else if (x.x > y.y && x.x > z.z) {
        const float s = Sqrt(1.0f + x.x - y.y - z.z) * 2.0f;
        q = {0.25f * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
    } else if (y.y > z.z) {
        const float s = Sqrt(1.0f + y.y - x.x - z.z) * 2.0f;
        q = {(y.x + x.y) / s, 0.25f * s, (z.y + y.z) / s, (z.x - x.z) / s};
    } else {
        const float s = Sqrt(1.0f + z.z - x.x - y.y) * 2.0f;
        q = {(z.x + x.z) / s, (z.y + y.z) / s, 0.25f * s, (x.y - y.x) / s};
    }
    return Normalize(q);
}

// ------------------------------------------------------------------------------------------------
// Entities, strings, engine components
// ------------------------------------------------------------------------------------------------

struct Entity {
    uint32_t index = 0;
    uint32_t generation = 0; // 0 = null
    constexpr explicit operator bool() const { return generation != 0; }
    friend constexpr bool operator==(Entity a, Entity b) { return a.index == b.index && a.generation == b.generation; }
};

// Fixed-capacity, zero-terminated UTF-8 text (component fields cannot own heap memory).
template <size_t N>
struct String {
    static_assert(N >= 2);
    char text[N] = {};
    void Set(const char* value) {
        size_t i = 0;
        for (; value != nullptr && value[i] != '\0' && i + 1 < N; ++i) {
            text[i] = value[i];
        }
        for (; i < N; ++i) {
            text[i] = '\0';
        }
    }
    const char* CStr() const { return text; }
};

struct LocalTransform {
    vec3 position;
    quat rotation;
    vec3 scale{1.0f, 1.0f, 1.0f};
    void Rotate(vec3 axis, float radians) { rotation = Normalize(AngleAxis(radians, axis) * rotation); }
};
struct Name {
    String<64> value;
};
struct Parent {
    Entity entity;
};
// The game's view (the active camera with the lowest entity index looks along its node's -Z axis). Same
// layout as the engine's vt::Camera (engine/scene/SceneComponents.h checks the same size).
struct Camera {
    float fovDegrees = 60.0f;
    float nearPlane = 0.1f;
    float farPlane = 500.0f;
    bool active = true;
};
static_assert(sizeof(Camera) == 16 && alignof(Camera) == 4, "vt::Camera must match the engine's layout");

// Curves (docs/Architecture.md 8). A curve is an asset (a .vtcurve file under assets/); these components
// refer to it by id (find one with vt::FindCurve). Same layouts as the engine's components.
// Draws the curve as a line of constant pixel width (in the game only if visibleInGame).
struct CurveRenderer {
    uint32_t curve = 0;
    vec3 color{1.0f, 0.62f, 0.1f}; // linear
    float widthPixels = 3.0f;
    bool depthTest = true;
    bool visibleInGame = false;
};
static_assert(sizeof(CurveRenderer) == 24 && alignof(CurveRenderer) == 4, "vt::CurveRenderer must match the engine's layout");
// A profile swept along the curve; the engine builds the mesh and draws it with `material`.
struct CurveSweep {
    uint32_t curve = 0;
    uint32_t profile = 0; // 0 circle, 1 rectangle
    float width = 0.3f;
    float height = 0.3f;
    uint32_t segments = 12;
    float uvScale = 1.0f;
    uint32_t material = 0;
};
static_assert(sizeof(CurveSweep) == 28 && alignof(CurveSweep) == 4, "vt::CurveSweep must match the engine's layout");
// Moves the entity along the curve at `speed` units per second (the curve's space is the entity's parent
// space); `distance` is the current arc length. The engine runs it every frame of the game.
struct PathFollower {
    uint32_t curve = 0;
    float speed = 2.0f;
    float distance = 0.0f;
    bool loop = true;
    bool orient = true; // -Z along the curve
};
static_assert(sizeof(PathFollower) == 16 && alignof(PathFollower) == 4, "vt::PathFollower must match the engine's layout");

// Keyframe animation (docs/Architecture.md 5.8). A clip is an asset (a .vtanim file under assets/, made in the
// editor's Animation panel); the Animator plays it on its entity and the entity's named descendants every frame
// of the game. Start, stop and seek it by setting the fields (find a clip with vt::FindAnimation).
enum class AnimationWrap : uint32_t { Once = 0, Loop = 1, PingPong = 2 };
struct Animator {
    uint32_t clip = 0;  // clip id, 0 = none
    uint32_t wrap = 1;  // AnimationWrap
    float time = 0.0f;  // playback position in seconds (PingPong: 0 .. 2 x duration, the second half backwards)
    float speed = 1.0f; // playback rate (negative: backwards)
    bool playing = true; // Once clears it at the end; a stopped Animator still holds its pose at `time`
};
static_assert(sizeof(Animator) == 20 && alignof(Animator) == 4, "vt::Animator must match the engine's layout");

// Game UI (docs/Architecture.md 10): screen-space elements drawn over the scene. An entity with a UiRect is a UI
// element (placed in its parent UiRect, or in the screen; the screen is 1080 UI pixels tall); UiPanel, UiButton
// and UiSlider draw its background, UiText its label. The engine runs the buttons and sliders before the game's
// systems: read `clicked` / `changed` in an Update system. Colours are linear RGBA.
enum class UiAlign : uint32_t { Left = 0, Center = 1, Right = 2 };
struct UiRect {
    vec2 anchor{0.5f, 0.5f}; // point of the parent rectangle (0,0 top left .. 1,1 bottom right)
    vec2 pivot{0.5f, 0.5f};  // own point placed there
    vec2 offset{0.0f, 0.0f}; // UI pixels, +y down
    vec2 size{200.0f, 60.0f};
    int32_t layer = 0;       // higher on top
};
static_assert(sizeof(UiRect) == 36 && alignof(UiRect) == 4, "vt::UiRect must match the engine's layout");
struct UiPanel {
    vec4 color{0.02f, 0.025f, 0.04f, 0.85f};
    float cornerRadius = 8.0f;
};
static_assert(sizeof(UiPanel) == 20 && alignof(UiPanel) == 4, "vt::UiPanel must match the engine's layout");
struct UiText {
    String<128> text; // UTF-8, one line
    vec4 color{0.95f, 0.96f, 0.98f, 1.0f};
    float size = 32.0f; // line height in UI pixels
    uint32_t align = 1; // UiAlign
};
static_assert(sizeof(UiText) == 152 && alignof(UiText) == 4, "vt::UiText must match the engine's layout");
struct UiButton {
    vec4 color{0.10f, 0.13f, 0.20f, 1.0f};
    vec4 hoverColor{0.16f, 0.20f, 0.30f, 1.0f};
    vec4 pressedColor{0.91f, 0.36f, 0.02f, 1.0f};
    float cornerRadius = 8.0f;
    bool interactable = true;
    bool hovered = false; // set by the engine
    bool pressed = false;
    bool clicked = false; // true for one frame after a click
    uint32_t clicks = 0;
};
static_assert(sizeof(UiButton) == 60 && alignof(UiButton) == 4, "vt::UiButton must match the engine's layout");
struct UiSlider {
    float value = 0.5f;
    float min = 0.0f;
    float max = 1.0f;
    vec4 trackColor{0.10f, 0.13f, 0.20f, 1.0f};
    vec4 fillColor{0.91f, 0.36f, 0.02f, 1.0f};
    vec4 handleColor{0.95f, 0.96f, 0.98f, 1.0f};
    bool interactable = true;
    bool dragging = false; // set by the engine
    bool changed = false;  // true in the frames the user moved it
};
static_assert(sizeof(UiSlider) == 64 && alignof(UiSlider) == 4, "vt::UiSlider must match the engine's layout");

// GPU particles (SDK 0.7.0, docs/Architecture.md 6.5): billboards spawned at the node, `rate` per second while
// `emitting`, plus `burst` once (the engine resets it to 0: e.g. `emitter.burst = 50` for an explosion). They move
// along the node's +Y axis spread over a cone, accelerate (world space), and fade from the start to the end size
// and colour over their lifetime. The GPU simulates and draws them; they live in world space.
// Hides the node (and its subtree) in the editor's view or in the game. A hidden node still collides.
struct Visibility {
    bool hiddenInEditor = false;
    bool hiddenInGame = false;
};
static_assert(sizeof(Visibility) == 2 && alignof(Visibility) == 1, "vt::Visibility must match the engine's layout");
// Draws a mesh with a material at the node (ids: FindMesh, FindMaterial).
struct MeshRenderer {
    uint32_t mesh = 0;
    uint32_t material = 0;
    bool castShadows = true;
};
static_assert(sizeof(MeshRenderer) == 12 && alignof(MeshRenderer) == 4, "vt::MeshRenderer must match the engine's layout");
enum class LightType : uint32_t { Directional = 0, Point = 1, Spot = 2, Ambient = 3 }; // Ambient: SDK 0.8.1
// A light at the node's world position; directional and spot lights shine along the node's -Z axis.
struct Light {
    uint32_t type = 1;            // LightType
    vec3 color{1.0f, 1.0f, 1.0f}; // linear
    float intensity = 1.0f;
    float range = 10.0f;          // point/spot: where the light fades to zero
    float innerConeDegrees = 20.0f;
    float outerConeDegrees = 30.0f;
    bool castShadows = false;     // directional and spot lights
    float shadowBias = 1.5f;      // shadow-map texels
};
static_assert(sizeof(Light) == 40 && alignof(Light) == 4, "vt::Light must match the engine's layout");
// Turns the node about its own axis (scaled by the time scale).
struct Spin {
    vec3 axis{0.0f, 1.0f, 0.0f};
    float radiansPerSecond = 1.0f;
};
static_assert(sizeof(Spin) == 16 && alignof(Spin) == 4, "vt::Spin must match the engine's layout");

struct ParticleEmitter {
    float rate = 30.0f;
    uint32_t burst = 0;
    uint32_t maxParticles = 500; // live at once (1..65536)
    float lifetimeMin = 1.0f;
    float lifetimeMax = 2.0f;
    float speedMin = 1.0f;
    float speedMax = 2.0f;
    float spreadDegrees = 25.0f; // half angle around +Y (180: every direction)
    float shapeRadius = 0.0f;    // spawn within this sphere
    vec3 acceleration{0.0f, -1.0f, 0.0f};
    float drag = 0.0f;
    float startSize = 0.25f;
    float endSize = 0.05f;
    vec4 startColor{1.0f, 0.6f, 0.2f, 1.0f}; // linear, alpha
    vec4 endColor{1.0f, 0.15f, 0.02f, 0.0f};
    uint32_t blend = 0; // 0 additive, 1 alpha
    bool emitting = true;
};
static_assert(sizeof(ParticleEmitter) == 100 && alignof(ParticleEmitter) == 4,
              "vt::ParticleEmitter must match the engine's layout");

// Physics (docs/Architecture.md 6.4). An entity with a Collider takes part in the simulation; without a
// RigidBody it is static. Same layouts as the engine's components.
enum class BodyMotion : uint32_t { Static = 0, Kinematic = 1, Dynamic = 2 };
struct RigidBody {
    uint32_t motion = 2;        // BodyMotion: dynamic bodies move by forces and contacts, kinematic ones with
                                // their node (they push dynamic bodies), static ones never
    float mass = 1.0f;          // kg
    float friction = 0.5f;
    float restitution = 0.0f;   // bounciness (0..1)
    float linearDamping = 0.05f;
    float angularDamping = 0.05f;
    float gravityScale = 1.0f;
    bool continuous = false;    // continuous collision detection for fast bodies
    bool allowSleeping = true;
    bool lockRotation = false;  // dynamic bodies never turn (a player capsule stays upright); SDK 0.8.1, in
                                // what was padding: older engines ignore it
};
static_assert(sizeof(RigidBody) == 32 && alignof(RigidBody) == 4, "vt::RigidBody must match the engine's layout");
enum class ColliderShape : uint32_t { Box = 0, Sphere = 1, Capsule = 2 };
// The shape in the node's space (the node's world scale stretches it). A trigger reports contacts only.
struct Collider {
    uint32_t shape = 0;         // ColliderShape
    vec3 size{1.0f, 1.0f, 1.0f}; // box: edge lengths
    float radius = 0.5f;        // sphere and capsule
    float height = 1.0f;        // capsule: the straight part, along the node's Y axis
    vec3 offset;
    bool trigger = false;
};
static_assert(sizeof(Collider) == 40 && alignof(Collider) == 4, "vt::Collider must match the engine's layout");

// ------------------------------------------------------------------------------------------------
// Reflection (component descriptions for the engine)
// ------------------------------------------------------------------------------------------------

struct Range {
    float min, max;
    constexpr Range(float lo, float hi) : min(lo), max(hi) {}
};
struct Hidden {};
struct ReadOnly {};
struct Color {};
struct EnumNames {
    const char* names; // "Idle\0Run\0Jump\0"
    constexpr explicit EnumNames(const char* list) : names(list) {}
};

template <typename T>
struct FieldType; // specialized for the supported field types
#define VT_SDK_FIELD_TYPE(CppType, Value)                                                                              \
    template <>                                                                                                        \
    struct FieldType<CppType> {                                                                                        \
        static constexpr uint32_t kValue = Value;                                                                      \
    }
VT_SDK_FIELD_TYPE(bool, VT_FIELD_BOOL);
VT_SDK_FIELD_TYPE(int32_t, VT_FIELD_I32);
VT_SDK_FIELD_TYPE(uint32_t, VT_FIELD_U32);
VT_SDK_FIELD_TYPE(float, VT_FIELD_F32);
VT_SDK_FIELD_TYPE(double, VT_FIELD_F64);
VT_SDK_FIELD_TYPE(vec2, VT_FIELD_VEC2);
VT_SDK_FIELD_TYPE(vec3, VT_FIELD_VEC3);
VT_SDK_FIELD_TYPE(vec4, VT_FIELD_VEC4);
VT_SDK_FIELD_TYPE(quat, VT_FIELD_QUAT);
VT_SDK_FIELD_TYPE(Entity, VT_FIELD_ENTITY);
#undef VT_SDK_FIELD_TYPE
template <size_t N>
struct FieldType<String<N>> {
    static constexpr uint32_t kValue = VT_FIELD_STRING;
};

namespace detail {
constexpr void Apply(VtFieldDesc& f, Range r) {
    f.flags |= VT_FIELD_RANGE;
    f.rangeMin = r.min;
    f.rangeMax = r.max;
}
constexpr void Apply(VtFieldDesc& f, Hidden) { f.flags |= VT_FIELD_HIDDEN; }
constexpr void Apply(VtFieldDesc& f, ReadOnly) { f.flags |= VT_FIELD_READ_ONLY; }
constexpr void Apply(VtFieldDesc& f, Color) { f.flags |= VT_FIELD_COLOR; }
constexpr void Apply(VtFieldDesc& f, EnumNames e) { f.enumNames = e.names; }

template <typename Member, typename... Attributes>
constexpr VtFieldDesc MakeField(const char* name, size_t offset, Attributes... attributes) {
    VtFieldDesc field{name, FieldType<Member>::kValue, static_cast<uint32_t>(offset), static_cast<uint32_t>(sizeof(Member)),
                      0, 0.0f, 0.0f, nullptr};
    (Apply(field, attributes), ...);
    return field;
}

inline const VtModuleHost* g_host = nullptr;
inline const VtModuleHost& Host() { return *g_host; }
} // namespace detail

template <typename T>
struct ComponentTraits; // VT_COMPONENT specializes it

// The engine id of a component type: user components get it when registered, engine components are looked
// up by name on first use.
template <typename T>
inline int32_t g_componentId = -1;

template <typename T>
int32_t ComponentId() {
    if (g_componentId<T> < 0 && ComponentTraits<T>::kEngine && detail::g_host != nullptr) {
        g_componentId<T> = detail::Host().componentFind(detail::Host().context, ComponentTraits<T>::Name());
    }
    return g_componentId<T>;
}

// ------------------------------------------------------------------------------------------------
// Logging (printf-style: %d %u %f %.Nf %s %%)
// ------------------------------------------------------------------------------------------------

namespace detail {
struct Writer {
    char* out;
    size_t capacity;
    size_t length = 0;
    void Put(char c) {
        if (length + 1 < capacity) {
            out[length++] = c;
        }
    }
    void Text(const char* s) {
        while (s != nullptr && *s != '\0') {
            Put(*s++);
        }
    }
    void Unsigned(uint64_t v) {
        char digits[24];
        int n = 0;
        do {
            digits[n++] = static_cast<char>('0' + v % 10);
            v /= 10;
        } while (v != 0);
        while (n > 0) {
            Put(digits[--n]);
        }
    }
    void Signed(int64_t v) {
        if (v < 0) {
            Put('-');
            Unsigned(static_cast<uint64_t>(-(v + 1)) + 1);
        } else {
            Unsigned(static_cast<uint64_t>(v));
        }
    }
    void Float(double v, int precision) {
        if (v != v) {
            Text("nan");
            return;
        }
        if (v < 0) {
            Put('-');
            v = -v;
        }
        double scale = 1.0;
        for (int i = 0; i < precision; ++i) {
            scale *= 10.0;
        }
        const uint64_t whole = static_cast<uint64_t>(v);
        uint64_t fraction = static_cast<uint64_t>((v - static_cast<double>(whole)) * scale + 0.5);
        uint64_t carry = whole;
        if (static_cast<double>(fraction) >= scale) {
            fraction = 0;
            ++carry;
        }
        Unsigned(carry);
        if (precision > 0) {
            Put('.');
            char digits[20];
            for (int i = precision - 1; i >= 0; --i) {
                digits[i] = static_cast<char>('0' + fraction % 10);
                fraction /= 10;
            }
            for (int i = 0; i < precision; ++i) {
                Put(digits[i]);
            }
        }
    }
};
inline void FormatArgs(Writer& w, const char* format) { w.Text(format); }
template <typename T, typename... Rest>
void FormatArgs(Writer& w, const char* format, T value, Rest... rest) {
    for (; *format != '\0'; ++format) {
        if (*format != '%') {
            w.Put(*format);
            continue;
        }
        ++format;
        int precision = 3;
        if (*format == '.' && format[1] >= '0' && format[1] <= '9') {
            precision = format[1] - '0';
            format += 2;
        }
        if (*format == '%') {
            w.Put('%');
            continue;
        }
        if constexpr (__is_same(T, const char*) || __is_same(T, char*)) {
            w.Text(value);
        } else if constexpr (__is_same(T, float) || __is_same(T, double)) {
            w.Float(static_cast<double>(value), precision);
        } else if constexpr (__is_same(T, bool)) {
            w.Text(value ? "true" : "false");
        } else if constexpr (static_cast<T>(-1) < static_cast<T>(0)) {
            w.Signed(static_cast<int64_t>(value));
        } else {
            w.Unsigned(static_cast<uint64_t>(value));
        }
        FormatArgs(w, format + (*format != '\0' ? 1 : 0), rest...);
        return;
    }
}
template <typename... Args>
void Write(int32_t level, const char* format, Args... args) {
    char buffer[512];
    Writer w{buffer, sizeof(buffer)};
    FormatArgs(w, format, args...);
    buffer[w.length] = '\0';
    if (g_host != nullptr) {
        Host().log(Host().context, level, buffer);
    }
}
} // namespace detail

template <typename... Args>
void Log(const char* format, Args... args) { detail::Write(2, format, args...); }
template <typename... Args>
void LogWarning(const char* format, Args... args) { detail::Write(3, format, args...); }
template <typename... Args>
void LogError(const char* format, Args... args) { detail::Write(4, format, args...); }

// ------------------------------------------------------------------------------------------------
// Curve queries (ABI 4): evaluated by the engine in double precision, in the curve's own space. They may be
// called anywhere in a system, ParallelEach included.
// ------------------------------------------------------------------------------------------------

// The id of the curve asset with this name (e.g. "assets/curves/Path.vtcurve"), 0 if there is none.
inline uint32_t FindCurve(const char* name) { return detail::Host().curveFind(detail::Host().context, name); }
// Arc length (0 if the curve does not exist).
inline float CurveLength(uint32_t curve) { return detail::Host().curveLength(detail::Host().context, curve); }
// The point at an arc-length distance from the start (clamped; wrapped around a closed curve).
inline vec3 CurvePoint(uint32_t curve, float distance) {
    float p[3] = {0.0f, 0.0f, 0.0f};
    detail::Host().curveSample(detail::Host().context, curve, distance, p, nullptr);
    return {p[0], p[1], p[2]};
}
// The unit tangent (direction of travel) at an arc-length distance.
inline vec3 CurveTangent(uint32_t curve, float distance) {
    float t[3] = {0.0f, 0.0f, 1.0f};
    detail::Host().curveSample(detail::Host().context, curve, distance, nullptr, t);
    return {t[0], t[1], t[2]};
}
struct CurveHit {
    vec3 point;            // the closest point of the curve
    float distance = 0.0f; // its arc length from the start
    bool found = false;    // false if the curve does not exist
};
inline CurveHit CurveClosest(uint32_t curve, vec3 point) {
    const float in[3] = {point.x, point.y, point.z};
    float out[3] = {0.0f, 0.0f, 0.0f};
    CurveHit hit;
    hit.found = detail::Host().curveClosest(detail::Host().context, curve, in, out, &hit.distance) != 0;
    hit.point = {out[0], out[1], out[2]};
    return hit;
}

// ------------------------------------------------------------------------------------------------
// Physics (ABI 5): the game's rigid bodies. Call them from systems (not inside ParallelEach). The engine
// steps the simulation after the game's systems, so forces act and contacts appear by the next frame.
// ------------------------------------------------------------------------------------------------

struct RayHit {
    Entity entity;
    vec3 point;
    vec3 normal{0.0f, 1.0f, 0.0f};
    float distance = 0.0f;
    bool hit = false;
};
// The closest non-trigger body along the ray (direction need not be unit length).
inline RayHit Raycast(vec3 origin, vec3 direction, float maxDistance) {
    const float o[3] = {origin.x, origin.y, origin.z};
    const float d[3] = {direction.x, direction.y, direction.z};
    VtRayHit out{};
    RayHit result;
    result.hit = detail::Host().physicsRaycast(detail::Host().context, o, d, maxDistance, &out) != 0;
    if (result.hit) {
        result.entity = Entity{out.entity.index, out.entity.generation};
        result.point = {out.point[0], out.point[1], out.point[2]};
        result.normal = {out.normal[0], out.normal[1], out.normal[2]};
        result.distance = out.distance;
    }
    return result;
}

namespace detail {
inline bool BodyApply(Entity e, uint32_t what, vec3 v) {
    const VtEntity entity{e.index, e.generation};
    const float value[3] = {v.x, v.y, v.z};
    return Host().bodyApply(Host().context, &entity, what, value) != 0;
}
} // namespace detail

// Dynamic bodies only; false if the entity has none. Forces and torques act during the next physics step.
inline bool AddForce(Entity e, vec3 force) { return detail::BodyApply(e, VT_BODY_FORCE, force); }
inline bool AddTorque(Entity e, vec3 torque) { return detail::BodyApply(e, VT_BODY_TORQUE, torque); }
inline bool AddImpulse(Entity e, vec3 impulse) { return detail::BodyApply(e, VT_BODY_IMPULSE, impulse); }
inline bool SetVelocity(Entity e, vec3 velocity) { return detail::BodyApply(e, VT_BODY_LINEAR_VELOCITY, velocity); }
inline bool SetAngularVelocity(Entity e, vec3 velocity) { return detail::BodyApply(e, VT_BODY_ANGULAR_VELOCITY, velocity); }
// Any body; zero for entities without one.
inline vec3 Velocity(Entity e) {
    const VtEntity entity{e.index, e.generation};
    float v[3] = {0.0f, 0.0f, 0.0f};
    detail::Host().bodyVelocity(detail::Host().context, &entity, v, nullptr);
    return {v[0], v[1], v[2]};
}
inline vec3 AngularVelocity(Entity e) {
    const VtEntity entity{e.index, e.generation};
    float v[3] = {0.0f, 0.0f, 0.0f};
    detail::Host().bodyVelocity(detail::Host().context, &entity, nullptr, v);
    return {v[0], v[1], v[2]};
}

inline vec3 Gravity() {
    float g[3] = {0.0f, 0.0f, 0.0f};
    detail::Host().physicsGravity(detail::Host().context, nullptr, g);
    return {g[0], g[1], g[2]};
}
inline void SetGravity(vec3 gravity) {
    const float g[3] = {gravity.x, gravity.y, gravity.z};
    detail::Host().physicsGravity(detail::Host().context, g, nullptr);
}

// ---- Input (module ABI 7, docs/Architecture.md 11.6) ----
// Key codes: the browser's KeyboardEvent.keyCode values.
namespace Key {
inline constexpr uint32_t Backspace = 8, Tab = 9, Enter = 13, Shift = 16, Control = 17, Alt = 18, Escape = 27,
                          Space = 32, PageUp = 33, PageDown = 34, End = 35, Home = 36, Left = 37, Up = 38, Right = 39,
                          Down = 40, Insert = 45, Delete = 46;
inline constexpr uint32_t Ctrl = Control, Digit0 = 48; // Digit0 + n (SDK 0.1 names)
inline constexpr uint32_t D0 = 48, D1 = 49, D2 = 50, D3 = 51, D4 = 52, D5 = 53, D6 = 54, D7 = 55, D8 = 56, D9 = 57;
inline constexpr uint32_t A = 65, B = 66, C = 67, D = 68, E = 69, F = 70, G = 71, H = 72, I = 73, J = 74, K = 75,
                          L = 76, M = 77, N = 78, O = 79, P = 80, Q = 81, R = 82, S = 83, T = 84, U = 85, V = 86,
                          W = 87, X = 88, Y = 89, Z = 90;
inline constexpr uint32_t F1 = 112, F2 = 113, F3 = 114, F4 = 115, F5 = 116, F6 = 117, F7 = 118, F8 = 119, F9 = 120,
                          F10 = 121, F11 = 122, F12 = 123;
} // namespace Key

enum class MouseButton : uint32_t { Left = 0, Right = 1, Middle = 2 };
enum class MouseAxis : uint32_t { X = 0, Y = 1, Wheel = 2 };

// An input action of the project's input map (the editor's Input panel; settings/input.vtinput), found by name
// with Registry::Action. Keep it in a global and query it from systems.
class Action {
public:
    Action() = default;
    explicit Action(int32_t id) : m_id(id) {}
    bool Valid() const { return m_id >= 0; }
    bool Down() const { return Query(VT_INPUT_DOWN) != 0.0f; }         // held (axis: non-zero)
    bool Pressed() const { return Query(VT_INPUT_PRESSED) != 0.0f; }   // went down this frame
    bool Released() const { return Query(VT_INPUT_RELEASED) != 0.0f; } // went up this frame
    float Value() const { return Query(VT_INPUT_VALUE); }              // button 0/1; axis: the sum

private:
    float Query(uint32_t what) const {
        return m_id < 0 ? 0.0f : detail::Host().inputAction(detail::Host().context, m_id, what);
    }
    int32_t m_id = -1;
};

inline bool KeyHeld(uint32_t key) {
    return detail::Host().inputQuery(detail::Host().context, VT_INPUT_KEY, key, VT_INPUT_DOWN) != 0.0f;
}
inline bool KeyPressed(uint32_t key) {
    return detail::Host().inputQuery(detail::Host().context, VT_INPUT_KEY, key, VT_INPUT_PRESSED) != 0.0f;
}
inline bool KeyReleased(uint32_t key) {
    return detail::Host().inputQuery(detail::Host().context, VT_INPUT_KEY, key, VT_INPUT_RELEASED) != 0.0f;
}
inline bool MouseHeld(MouseButton b) {
    return detail::Host().inputQuery(detail::Host().context, VT_INPUT_MOUSE_BUTTON, static_cast<uint32_t>(b),
                                     VT_INPUT_DOWN) != 0.0f;
}
inline bool MousePressed(MouseButton b) {
    return detail::Host().inputQuery(detail::Host().context, VT_INPUT_MOUSE_BUTTON, static_cast<uint32_t>(b),
                                     VT_INPUT_PRESSED) != 0.0f;
}
inline bool MouseReleased(MouseButton b) {
    return detail::Host().inputQuery(detail::Host().context, VT_INPUT_MOUSE_BUTTON, static_cast<uint32_t>(b),
                                     VT_INPUT_RELEASED) != 0.0f;
}
// Pixels moved this frame (also while the pointer is locked).
inline vec2 MouseDelta() {
    const auto& h = detail::Host();
    return {h.inputQuery(h.context, VT_INPUT_MOUSE_AXIS, 0, VT_INPUT_VALUE),
            h.inputQuery(h.context, VT_INPUT_MOUSE_AXIS, 1, VT_INPUT_VALUE)};
}
// Wheel notches this frame (positive: scrolled down / towards the user).
inline float MouseWheel() {
    return detail::Host().inputQuery(detail::Host().context, VT_INPUT_MOUSE_AXIS, 2, VT_INPUT_VALUE);
}
// The pointer in the game screen's pixels (top left 0, 0).
inline vec2 MousePosition() {
    float m[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    detail::Host().inputMouse(detail::Host().context, m);
    return {m[0], m[1]};
}
inline bool MouseInside() {
    float m[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    detail::Host().inputMouse(detail::Host().context, m);
    return m[2] != 0.0f;
}
inline bool PointerLocked() {
    float m[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    detail::Host().inputMouse(detail::Host().context, m);
    return m[3] != 0.0f;
}
// Hides the pointer and keeps MouseDelta coming (first-person cameras). The browser grants it after a click
// or key press; Escape always releases it.
inline void LockPointer(bool locked) { detail::Host().inputSetPointerLock(detail::Host().context, locked ? 1 : 0); }

struct Contact {
    bool begin = true; // false: the two stopped touching
    Entity a;
    Entity b;
    vec3 point;  // begin only
    vec3 normal; // begin only, from a to b
    // The other entity if `e` is one of the two, else a null entity.
    Entity Other(Entity e) const { return a == e ? b : (b == e ? a : Entity{}); }
};
// Calls fn(const Contact&) for every contact that began or ended during the last physics update.
template <typename Fn>
void ForEachContact(Fn&& fn) {
    constexpr uint32_t kBatch = 32;
    VtContact batch[kBatch];
    uint32_t first = 0;
    for (;;) {
        const uint32_t total = detail::Host().physicsContacts(detail::Host().context, first, batch, kBatch);
        const uint32_t count = total > first ? (total - first < kBatch ? total - first : kBatch) : 0;
        for (uint32_t i = 0; i < count; ++i) {
            const VtContact& c = batch[i];
            Contact contact;
            contact.begin = c.kind == 0;
            contact.a = Entity{c.a.index, c.a.generation};
            contact.b = Entity{c.b.index, c.b.generation};
            contact.point = {c.point[0], c.point[1], c.point[2]};
            contact.normal = {c.normal[0], c.normal[1], c.normal[2]};
            fn(contact);
        }
        first += count;
        if (count == 0 || first >= total) {
            return;
        }
    }
}

// Animation clips (ABI 6). Allowed inside parallel queries.
// The id of the clip asset with this name (e.g. "assets/animations/Door.vtanim"), 0 if there is none.
inline uint32_t FindAnimation(const char* name) {
    return detail::Host().animationFind(detail::Host().context, name);
}
// The clip's duration in seconds (0 if the clip does not exist).
inline float AnimationDuration(uint32_t clip) {
    return detail::Host().animationDuration(detail::Host().context, clip);
}

// Assets and game flow (ABI 8).
// The id of a mesh or material by the name the editor lists ("Cube", "Sphere", a model part, a material asset),
// for MeshRenderer; -1 if there is none. Allowed inside parallel queries.
inline int32_t FindMesh(const char* name) { return detail::Host().meshFind(detail::Host().context, name); }
inline int32_t FindMaterial(const char* name) { return detail::Host().materialFind(detail::Host().context, name); }
// After this frame, the scene goes back to how it was when the game started (entities, components, bodies,
// gravity, time scale) and the Start systems run again. Global variables of the module keep their values.
inline void ResetScene() { detail::Host().sceneReset(detail::Host().context); }
// The world's time scale (physics, animation, path followers, spin, particles, DeltaTime); 0 pauses the world
// while the game UI and input keep working (menus). Back to 1 on start and reset.
inline float TimeScale() {
    float value = 1.0f;
    detail::Host().timeScale(detail::Host().context, nullptr, &value);
    return value;
}
inline void SetTimeScale(float scale) { detail::Host().timeScale(detail::Host().context, &scale, nullptr); }

// ------------------------------------------------------------------------------------------------
// Queries and systems
// ------------------------------------------------------------------------------------------------

enum class Phase : uint32_t { Start = VT_PHASE_START, Update = VT_PHASE_UPDATE, LateUpdate = VT_PHASE_LATE_UPDATE };

namespace detail {
template <typename T>
struct Plain {
    using Type = T;
    static constexpr bool kWrite = true;
};
template <typename T>
struct Plain<const T> {
    using Type = T;
    static constexpr bool kWrite = false;
};
template <typename T>
using Bare = typename Plain<T>::Type;
} // namespace detail

// Every entity that has all of Ts. `const T` is read-only; a non-const T marks the component as changed.
template <typename... Ts>
class Query {
    static_assert(sizeof...(Ts) >= 1 && sizeof...(Ts) <= VT_QUERY_MAX_COMPONENTS, "1 to 8 components per query");

public:
    template <typename Fn>
    void Each(Fn&& fn) {
        Run([&](const VtChunk& chunk, uint32_t row) { Call(fn, chunk, row, Indices<sizeof...(Ts)>{}); });
    }
    template <typename Fn>
    void EachWithEntity(Fn&& fn) {
        Run([&](const VtChunk& chunk, uint32_t row) {
            const Entity entity{chunk.entities[row].index, chunk.entities[row].generation};
            CallWithEntity(fn, entity, chunk, row, Indices<sizeof...(Ts)>{});
        });
    }
    uint32_t Count() {
        uint32_t total = 0;
        Run([&](const VtChunk&, uint32_t) { ++total; });
        return total;
    }
    // Like Each, but chunks of entities are processed on several threads at once: fn must only touch the
    // components it is given (and its own thread-safe state), and may call vt::Log and KeyDown; creating,
    // destroying, adding, removing or reading other entities inside is an error that stops the system.
    template <typename Fn>
    void ParallelEach(Fn&& fn) {
        RunParallel(fn, &EachChunk<Fn>);
    }
    template <typename Fn>
    void ParallelEachWithEntity(Fn&& fn) {
        RunParallel(fn, &EachChunkWithEntity<Fn>);
    }

private:
    template <size_t... I>
    struct IndexList {};
    template <size_t N, size_t... I>
    struct MakeIndices : MakeIndices<N - 1, N - 1, I...> {};
    template <size_t... I>
    struct MakeIndices<0, I...> {
        using Type = IndexList<I...>;
    };
    template <size_t N>
    using Indices = typename MakeIndices<N>::Type;

    template <typename Fn, size_t... I>
    static void Call(Fn& fn, const VtChunk& chunk, uint32_t row, IndexList<I...>) {
        fn(static_cast<Ts*>(chunk.columns[I])[row]...);
    }
    template <typename Fn, size_t... I>
    static void CallWithEntity(Fn& fn, Entity entity, const VtChunk& chunk, uint32_t row, IndexList<I...>) {
        fn(entity, static_cast<Ts*>(chunk.columns[I])[row]...);
    }

    template <typename Fn>
    static void EachChunk(void* user, const VtChunk* chunk) {
        Fn& fn = *static_cast<Fn*>(user);
        for (uint32_t row = 0; row < chunk->count; ++row) {
            Call(fn, *chunk, row, Indices<sizeof...(Ts)>{});
        }
    }
    template <typename Fn>
    static void EachChunkWithEntity(void* user, const VtChunk* chunk) {
        Fn& fn = *static_cast<Fn*>(user);
        for (uint32_t row = 0; row < chunk->count; ++row) {
            const Entity entity{chunk->entities[row].index, chunk->entities[row].generation};
            CallWithEntity(fn, entity, *chunk, row, Indices<sizeof...(Ts)>{});
        }
    }

    // The component ids and write mask of the query; false if a component is not registered (then no
    // entity can have it).
    static bool Describe(uint32_t (&ids)[sizeof...(Ts)], uint32_t& mask) {
        const uint32_t found[] = {static_cast<uint32_t>(ComponentId<detail::Bare<Ts>>())...};
        const bool writes[] = {detail::Plain<Ts>::kWrite...};
        mask = 0;
        for (uint32_t i = 0; i < sizeof...(Ts); ++i) {
            if (static_cast<int32_t>(found[i]) < 0) {
                return false;
            }
            ids[i] = found[i];
            mask |= writes[i] ? (1u << i) : 0u;
        }
        return true;
    }

    template <typename Fn>
    void RunParallel(Fn& fn, VtChunkFn chunkFn) {
        uint32_t ids[sizeof...(Ts)];
        uint32_t mask = 0;
        if (!Describe(ids, mask)) {
            return;
        }
        const VtModuleHost& host = detail::Host();
        host.queryParallel(host.context, ids, sizeof...(Ts), mask, chunkFn, &fn);
    }

    template <typename Visit>
    void Run(Visit&& visit) {
        uint32_t ids[sizeof...(Ts)];
        uint32_t mask = 0;
        if (!Describe(ids, mask)) {
            return;
        }
        const VtModuleHost& host = detail::Host();
        const uint32_t query = host.queryBegin(host.context, ids, sizeof...(Ts), mask);
        if (query == 0) {
            return;
        }
        VtChunk chunk;
        while (host.queryNext(host.context, query, &chunk) != 0) {
            for (uint32_t row = 0; row < chunk.count; ++row) {
                visit(chunk, row);
            }
        }
        host.queryEnd(host.context, query);
    }
};

class SystemContext {
public:
    explicit SystemContext(const VtFrame* frame) : m_frame(frame) {}

    float DeltaTime() const { return m_frame->deltaTime; } // scaled by TimeScale()
    float UnscaledDeltaTime() const { return m_frame->unscaledDeltaTime; }
    float Time() const { return static_cast<float>(m_frame->time); }
    double TimePrecise() const { return m_frame->time; }
    uint32_t Frame() const { return m_frame->frame; }

    template <typename... Ts, typename Fn>
    void Each(Fn&& fn) {
        Query<Ts...>().Each(static_cast<Fn&&>(fn));
    }
    template <typename... Ts, typename Fn>
    void EachWithEntity(Fn&& fn) {
        Query<Ts...>().EachWithEntity(static_cast<Fn&&>(fn));
    }
    // Parallel versions (see Query::ParallelEach): fn runs on several threads at once.
    template <typename... Ts, typename Fn>
    void ParallelEach(Fn&& fn) {
        Query<Ts...>().ParallelEach(static_cast<Fn&&>(fn));
    }
    template <typename... Ts, typename Fn>
    void ParallelEachWithEntity(Fn&& fn) {
        Query<Ts...>().ParallelEachWithEntity(static_cast<Fn&&>(fn));
    }

    Entity Create() {
        VtEntity out{};
        Host().entityCreate(Host().context, &out);
        return {out.index, out.generation};
    }
    // Destroy, Add and Remove take effect when the system returns.
    void Destroy(Entity e) {
        const VtEntity v{e.index, e.generation};
        Host().entityDestroy(Host().context, &v);
    }
    // A copy of the entity with its components and descendants (a prefab placed in the scene, hidden, can be
    // copied this way). The copy's components and children appear when the system returns; an Add on the copy
    // in the same system (after Clone) replaces the copied value, e.g. a new LocalTransform.
    Entity Clone(Entity e) {
        const VtEntity v{e.index, e.generation};
        VtEntity out{};
        return Host().entityClone(Host().context, &v, &out) != 0 ? Entity{out.index, out.generation} : Entity{};
    }
    bool Alive(Entity e) const {
        const VtEntity v{e.index, e.generation};
        return Host().entityAlive(Host().context, &v) != 0;
    }
    template <typename T>
    void Add(Entity e, const T& value = T{}) {
        const VtEntity v{e.index, e.generation};
        if (ComponentId<T>() >= 0) {
            Host().componentAdd(Host().context, &v, static_cast<uint32_t>(ComponentId<T>()), &value);
        }
    }
    template <typename T>
    void Remove(Entity e) {
        const VtEntity v{e.index, e.generation};
        if (ComponentId<T>() >= 0) {
            Host().componentRemove(Host().context, &v, static_cast<uint32_t>(ComponentId<T>()));
        }
    }
    // Null if the entity has no T. Valid until the system returns.
    template <typename T>
    T* Get(Entity e) {
        return static_cast<T*>(Raw(e, ComponentId<T>(), 1));
    }
    template <typename T>
    const T* Read(Entity e) const {
        return static_cast<const T*>(Raw(e, ComponentId<T>(), 0));
    }
    template <typename T>
    bool Has(Entity e) const {
        return Raw(e, ComponentId<T>(), 0) != nullptr;
    }
    bool KeyDown(uint32_t key) const { return Host().keyDown(Host().context, key) != 0; }

private:
    static const VtModuleHost& Host() { return detail::Host(); }
    static void* Raw(Entity e, int32_t id, int32_t write) {
        if (id < 0) {
            return nullptr;
        }
        const VtEntity v{e.index, e.generation};
        return Host().componentGet(Host().context, &v, static_cast<uint32_t>(id), write);
    }
    const VtFrame* m_frame;
};

using SystemFunction = void (*)(SystemContext&);

// What VT_GAME_MODULE's body registers.
class Registry {
public:
    template <typename T>
    bool Component() {
        static_assert(!ComponentTraits<T>::kEngine, "engine components are already registered");
        static_assert(__is_trivially_copyable(T) && !__is_polymorphic(T), "components are plain data");
        uint32_t count = 0;
        const VtFieldDesc* fields = ComponentTraits<T>::Fields(count);
        static const T defaults{};
        const VtComponentDesc desc{ComponentTraits<T>::Name(), ComponentTraits<T>::kVersion, sizeof(T), alignof(T),
                                   count, fields, &defaults};
        const int32_t id = detail::Host().componentRegister(detail::Host().context, &desc);
        g_componentId<T> = id;
        m_ok = m_ok && id >= 0;
        return id >= 0;
    }
    bool System(const char* name, Phase phase, SystemFunction function) {
        const int32_t status = detail::Host().systemRegister(detail::Host().context, name, static_cast<uint32_t>(phase),
                                                             &Trampoline, reinterpret_cast<void*>(function));
        m_ok = m_ok && status == 0;
        return status == 0;
    }
    // An input action by name (call in the module body). The project's input map describes it (Window > Input in
    // the editor: kind, keys, mouse); an action missing from the map never fires.
    vt::Action Action(const char* name) {
        const int32_t id = detail::Host().inputActionFind(detail::Host().context, name);
        m_ok = m_ok && id >= 0;
        return vt::Action(id);
    }
    bool Ok() const { return m_ok; }

private:
    static void Trampoline(void* user, const VtFrame* frame) {
        SystemContext context(frame);
        reinterpret_cast<SystemFunction>(user)(context);
    }
    bool m_ok = true;
};

namespace detail {
inline int32_t Start(const VtModuleHost* host, void (*body)(Registry&)) {
    if (host == nullptr || host->abiVersion < VT_MODULE_ABI_VERSION) {
        return -1; // built against a newer engine than the one loading it
    }
    g_host = host;
    Registry registry;
    body(registry);
    return registry.Ok() ? 0 : -1;
}
} // namespace detail

} // namespace vt

// Engine components (looked up by name).
#define VT_SDK_ENGINE_COMPONENT(Type, EngineName)                                                                      \
    template <>                                                                                                        \
    struct vt::ComponentTraits<Type> {                                                                                 \
        static constexpr bool kEngine = true;                                                                          \
        static constexpr const char* Name() { return EngineName; }                                                     \
    }
VT_SDK_ENGINE_COMPONENT(vt::LocalTransform, "vt::LocalTransform");
VT_SDK_ENGINE_COMPONENT(vt::Name, "vt::Name");
VT_SDK_ENGINE_COMPONENT(vt::Parent, "vt::Parent");
VT_SDK_ENGINE_COMPONENT(vt::Camera, "vt::Camera");
VT_SDK_ENGINE_COMPONENT(vt::CurveRenderer, "vt::CurveRenderer");
VT_SDK_ENGINE_COMPONENT(vt::CurveSweep, "vt::CurveSweep");
VT_SDK_ENGINE_COMPONENT(vt::PathFollower, "vt::PathFollower");
VT_SDK_ENGINE_COMPONENT(vt::RigidBody, "vt::RigidBody");
VT_SDK_ENGINE_COMPONENT(vt::Collider, "vt::Collider");
VT_SDK_ENGINE_COMPONENT(vt::Animator, "vt::Animator");
VT_SDK_ENGINE_COMPONENT(vt::UiRect, "vt::UiRect");
VT_SDK_ENGINE_COMPONENT(vt::UiPanel, "vt::UiPanel");
VT_SDK_ENGINE_COMPONENT(vt::UiText, "vt::UiText");
VT_SDK_ENGINE_COMPONENT(vt::UiButton, "vt::UiButton");
VT_SDK_ENGINE_COMPONENT(vt::UiSlider, "vt::UiSlider");
VT_SDK_ENGINE_COMPONENT(vt::ParticleEmitter, "vt::ParticleEmitter");
VT_SDK_ENGINE_COMPONENT(vt::Visibility, "vt::Visibility");
VT_SDK_ENGINE_COMPONENT(vt::MeshRenderer, "vt::MeshRenderer");
VT_SDK_ENGINE_COMPONENT(vt::Light, "vt::Light");
VT_SDK_ENGINE_COMPONENT(vt::Spin, "vt::Spin");

// Declares a game component and its fields (inspector, saving, hot reload). Use at global namespace scope.
#define VT_COMPONENT(Type, VersionNumber, ...)                                                                         \
    template <>                                                                                                        \
    struct vt::ComponentTraits<Type> {                                                                                 \
        using Self = Type;                                                                                             \
        static constexpr bool kEngine = false;                                                                         \
        static constexpr uint32_t kVersion = VersionNumber;                                                            \
        static constexpr const char* Name() { return #Type; }                                                          \
        static const VtFieldDesc* Fields(uint32_t& count) {                                                            \
            static constexpr VtFieldDesc fields[] = {__VA_ARGS__};                                                     \
            count = sizeof(fields) / sizeof(fields[0]);                                                                \
            return fields;                                                                                             \
        }                                                                                                              \
    }

#define VT_FIELD(member, ...)                                                                                          \
    ::vt::detail::MakeField<decltype(Self::member)>(#member, offsetof(Self, member) __VA_OPT__(, ) __VA_ARGS__)

// Defines the module's entry points; the body registers components and systems.
#define VT_GAME_MODULE(registryName)                                                                                   \
    static void VtGameModuleBody(::vt::Registry& registryName);                                                        \
    VT_MODULE_EXPORT int32_t vt_module_register(const VtModuleHost* host) {                                            \
        return ::vt::detail::Start(host, &VtGameModuleBody);                                                           \
    }                                                                                                                  \
    VT_MODULE_EXPORT void vt_module_shutdown(void) {                                                                   \
        ::vt::detail::g_host = nullptr;                                                                                \
    }                                                                                                                  \
    static void VtGameModuleBody(::vt::Registry& registryName)
