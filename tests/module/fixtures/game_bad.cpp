// A game module whose registration fails (duplicate component) and one whose system traps: the engine must
// keep the previous module (registration) and survive the trap.
#include <verteron/sdk.h>

struct Mover {
    float speed = 1.0f;
};
VT_COMPONENT(Mover, 1, VT_FIELD(speed));

static void Trap(vt::SystemContext&) {
    __builtin_trap();
}

VT_GAME_MODULE(game) {
#ifdef VT_FIXTURE_FAIL_REGISTER
    game.Component<Mover>();
    game.Component<Mover>(); // the name is taken: registration fails
#else
    game.Component<Mover>();
    game.System("Trap", vt::Phase::Update, Trap);
#endif
}
