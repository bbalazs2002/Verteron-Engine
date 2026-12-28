// Game module fixture for parallel queries: many entities updated with ParallelEach on the job system's
// workers (allocating there too), static data that must survive the per-thread instantiation, and (with
// VT_FIXTURE_PARALLEL_MISUSE) a host call that is not allowed inside a parallel query.
#include <verteron/sdk.h>

#include <vector>

struct Particle {
    float velocity = 1.0f;
    int32_t updates = 0;
};
VT_COMPONENT(Particle, 1, VT_FIELD(velocity), VT_FIELD(updates));

namespace {
// Relocated data (a pointer into the module's own data) and a value set by a static constructor: both are
// set up once on the main thread and must not be reset when the module is instantiated on the workers.
const char* g_name = "particles";
int Startup() {
    volatile int value = 42; // not folded into the data segment: runs as a static constructor
    return value;
}
int g_ready = Startup();
} // namespace

static void Spawn(vt::SystemContext& ctx) {
    if (g_ready != 42 || g_name[0] != 'p') {
        __builtin_trap(); // the module's data was re-initialized by a worker instantiation
    }
    for (int i = 0; i < 4000; ++i) {
        const vt::Entity e = ctx.Create();
        ctx.Add(e, vt::LocalTransform{});
        Particle particle;
        particle.velocity = static_cast<float>(i % 7);
        ctx.Add(e, particle);
    }
    vt::Log("%s: spawned", g_name);
}

static void Move(vt::SystemContext& ctx) {
    const float dt = ctx.DeltaTime();
    ctx.ParallelEach<vt::LocalTransform, Particle>([dt](vt::LocalTransform& t, Particle& p) {
        std::vector<int> scratch(4, 1); // the module heap is used from every thread
        t.position.x += p.velocity * dt;
        p.updates += scratch[3];
    });
}

#if VT_FIXTURE_PARALLEL_MISUSE
static void Misuse(vt::SystemContext& ctx) {
    ctx.ParallelEach<Particle>([&ctx](Particle&) { ctx.Create(); });
}
#endif

VT_GAME_MODULE(game) {
    game.Component<Particle>();
    game.System("Spawn", vt::Phase::Start, Spawn);
    game.System("Move", vt::Phase::Update, Move);
#if VT_FIXTURE_PARALLEL_MISUSE
    game.System("Misuse", vt::Phase::LateUpdate, Misuse);
#endif
}
