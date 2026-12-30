// Game code of this project (C++20, Verteron SDK). The editor builds it when you save a file under src/
// (File > Build game code, Ctrl+B) and reloads it without losing the scene's state. Press Play to run it.
//
// Components are plain structs; VT_COMPONENT lists the fields the editor shows and saves. Systems are
// functions that run every frame in Play mode over the entities that have the components they ask for.
// Select an entity and use "Add Component" in the Details panel to give it a Bob, a Rider or a Walker.
#include <verteron/sdk.h>

// Moves an entity up and down.
struct Bob {
    float height = 0.5f;   // metres
    float speed = 2.0f;    // radians per second
    float phase = 0.0f;
    vt::vec3 origin;       // where it started (set at Start)
};
VT_COMPONENT(Bob, 1,
             VT_FIELD(height, vt::Range(0.0f, 10.0f)),
             VT_FIELD(speed, vt::Range(0.0f, 20.0f)),
             VT_FIELD(phase, vt::Hidden()),
             VT_FIELD(origin, vt::Hidden()));

static void StartBobbing(vt::SystemContext& ctx) {
    int count = 0;
    ctx.Each<const vt::LocalTransform, Bob>([&](const vt::LocalTransform& transform, Bob& bob) {
        bob.origin = transform.position;
        bob.phase = 0.0f;
        ++count;
    });
    vt::Log("Bob: %d entities", count);
}

// ParallelEach spreads the entities over several threads: the function may only change the components it
// is given (here each entity's own transform and Bob), so it is safe to run for many entities at once.
static void UpdateBobbing(vt::SystemContext& ctx) {
    const float dt = ctx.DeltaTime();
    ctx.ParallelEach<vt::LocalTransform, Bob>([dt](vt::LocalTransform& transform, Bob& bob) {
        bob.phase += bob.speed * dt;
        transform.position = bob.origin;
        transform.position.y += vt::Sin(bob.phase) * bob.height;
    });
}

// Rides along a curve (assets/curves/Path.vtcurve, or the editor demo's "Orbit Track") at constant speed,
// facing the way it moves. The engine's vt::PathFollower component does the same without code; this shows
// the curve queries game code can use: vt::FindCurve, vt::CurveLength, vt::CurvePoint, vt::CurveTangent and
// vt::CurveClosest.
struct Rider {
    float speed = 2.5f;    // metres per second along the curve
    float distance = 0.0f; // how far along it is
    uint32_t curve = 0;    // set at Start
};
VT_COMPONENT(Rider, 1,
             VT_FIELD(speed, vt::Range(-20.0f, 20.0f)),
             VT_FIELD(distance, vt::Hidden()),
             VT_FIELD(curve, vt::Hidden()));

static void StartRiding(vt::SystemContext& ctx) {
    uint32_t curve = vt::FindCurve("assets/curves/Path.vtcurve");
    if (curve == 0) {
        curve = vt::FindCurve("Orbit Track");
    }
    int count = 0;
    ctx.Each<const vt::LocalTransform, Rider>([&](const vt::LocalTransform& transform, Rider& rider) {
        rider.curve = curve;
        rider.distance = vt::CurveClosest(curve, transform.position).distance; // start where it stands
        ++count;
    });
    vt::Log("Rider: %d entities on a %.1f m curve", count, static_cast<double>(vt::CurveLength(curve)));
}

static void UpdateRiding(vt::SystemContext& ctx) {
    const float dt = ctx.DeltaTime();
    ctx.ParallelEach<vt::LocalTransform, Rider>([dt](vt::LocalTransform& transform, Rider& rider) {
        rider.distance += rider.speed * dt; // closed curves wrap around by themselves
        transform.position = vt::CurvePoint(rider.curve, rider.distance);
        const vt::vec3 forward = vt::CurveTangent(rider.curve, rider.distance) * (rider.speed < 0.0f ? -1.0f : 1.0f);
        transform.rotation = vt::LookRotation(forward, vt::vec3(0.0f, 1.0f, 0.0f));
    });
}

// Walks on the ground with the keyboard (W A S D or the arrows). The keys belong to input actions, declared
// in the module body below: the editor's Input panel (Edit > Input...) rebinds them for the project.
// Systems can also read keys and the mouse directly: vt::KeyPressed(vt::Key::E), vt::MouseDelta(), ...
struct Walker {
    float speed = 3.0f; // metres per second
};
VT_COMPONENT(Walker, 1, VT_FIELD(speed, vt::Range(0.0f, 20.0f)));

static vt::Action g_moveX;
static vt::Action g_moveZ;

static void UpdateWalking(vt::SystemContext& ctx) {
    const vt::vec3 step = vt::vec3(g_moveX.Value(), 0.0f, -g_moveZ.Value()) * ctx.DeltaTime();
    ctx.Each<vt::LocalTransform, const Walker>([&](vt::LocalTransform& transform, const Walker& walker) {
        transform.position += step * walker.speed;
    });
}

VT_GAME_MODULE(game) {
    g_moveX = game.AxisAction("Move X", "Walk left and right",
                              {vt::Binding::Key(vt::Key::D), vt::Binding::Key(vt::Key::A, -1.0f),
                               vt::Binding::Key(vt::Key::Right), vt::Binding::Key(vt::Key::Left, -1.0f)});
    g_moveZ = game.AxisAction("Move Z", "Walk forward and back",
                              {vt::Binding::Key(vt::Key::W), vt::Binding::Key(vt::Key::S, -1.0f),
                               vt::Binding::Key(vt::Key::Up), vt::Binding::Key(vt::Key::Down, -1.0f)});
    game.Component<Bob>();
    game.Component<Rider>();
    game.Component<Walker>();
    game.System("StartBobbing", vt::Phase::Start, StartBobbing);
    game.System("UpdateBobbing", vt::Phase::Update, UpdateBobbing);
    game.System("StartRiding", vt::Phase::Start, StartRiding);
    game.System("UpdateRiding", vt::Phase::Update, UpdateRiding);
    game.System("UpdateWalking", vt::Phase::Update, UpdateWalking);
}
