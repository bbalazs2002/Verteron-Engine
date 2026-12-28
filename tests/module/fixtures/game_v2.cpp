// Version 2 of the game fixture (hot reload): Mover gains a field and loses none; speed keeps its value.
#include <verteron/sdk.h>

struct Mover {
    float bonus = 5.0f; // new field (default value expected after the reload)
    float speed = 2.0f;
    int32_t steps = 0;
    vt::String<32> label; // grew: the old text must survive
};
VT_COMPONENT(Mover, 2, VT_FIELD(bonus), VT_FIELD(speed), VT_FIELD(steps), VT_FIELD(label));

static void MoveSystem(vt::SystemContext& ctx) {
    ctx.Each<vt::LocalTransform, Mover>([&](vt::LocalTransform& t, Mover& m) {
        t.position.y += (m.speed + m.bonus) * ctx.DeltaTime();
        m.steps += 10;
    });
}

VT_GAME_MODULE(game) {
    game.Component<Mover>();
    game.System("Move", vt::Phase::Update, MoveSystem);
}
