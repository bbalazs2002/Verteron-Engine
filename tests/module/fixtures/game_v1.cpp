// Game module fixture built with the SDK (version 1): a component, a Start and an Update system, engine
// component access, entity creation and logging.
#include <verteron/sdk.h>

struct Mover {
    float speed = 2.0f;
    int32_t steps = 0;
    vt::String<16> label;
};
VT_COMPONENT(Mover, 1, VT_FIELD(speed, vt::Range(0.f, 10.f)), VT_FIELD(steps), VT_FIELD(label));

static void SpawnSystem(vt::SystemContext& ctx) {
    const vt::Entity e = ctx.Create();
    ctx.Add(e, vt::LocalTransform{});
    Mover mover;
    mover.label.Set("spawned");
    ctx.Add(e, mover);
    vt::Log("spawned entity %u", e.index);
}

static void MoveSystem(vt::SystemContext& ctx) {
    ctx.Each<vt::LocalTransform, Mover>([&](vt::LocalTransform& t, Mover& m) {
        t.position.x += m.speed * ctx.DeltaTime();
        ++m.steps;
    });
}

VT_GAME_MODULE(game) {
    game.Component<Mover>();
    game.System("Spawn", vt::Phase::Start, SpawnSystem);
    game.System("Move", vt::Phase::Update, MoveSystem);
}
