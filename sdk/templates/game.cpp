// Game code of this project (C++20, Verteron SDK). The editor builds it when you save a file under src/
// (File > Build game code, Ctrl+B) and reloads it without losing the scene's state. Press Play to run it.
//
// Components are plain structs; VT_COMPONENT lists the fields the editor shows and saves. Systems are
// functions that run every frame in Play mode over the entities that have the components they ask for.
// Select an entity and use "Add Component" in the Details panel to give it a Bob.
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

VT_GAME_MODULE(game) {
    game.Component<Bob>();
    game.System("StartBobbing", vt::Phase::Start, StartBobbing);
    game.System("UpdateBobbing", vt::Phase::Update, UpdateBobbing);
}
