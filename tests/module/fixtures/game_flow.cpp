// Game module fixture for the game flow and asset calls (SDK 0.8.0, module ABI 8): Clone, FindMesh,
// SetTimeScale, UnscaledDeltaTime, ResetScene and the engine's Visibility component.
#include <verteron/sdk.h>

// Marks the template the module copies once (frame 0).
struct Template {
    int32_t copies = 0;
};
VT_COMPONENT(Template, 1, VT_FIELD(copies));

// What the module saw last frame (one entity, made by Start).
struct FlowProbe {
    float delta = -1.0f;
    float unscaled = -1.0f;
    int32_t mesh = -2;
    int32_t frames = 0;
};
VT_COMPONENT(FlowProbe, 1, VT_FIELD(delta), VT_FIELD(unscaled), VT_FIELD(mesh), VT_FIELD(frames));

static void StartSystem(vt::SystemContext& ctx) {
    ctx.Add(ctx.Create(), FlowProbe{});
}

static void FlowSystem(vt::SystemContext& ctx) {
    vt::Entity source;
    ctx.EachWithEntity<Template>([&](vt::Entity e, Template& t) {
        if (t.copies == 0) {
            t.copies = 1;
            source = e;
        }
    });
    if (source) {
        const vt::Entity copy = ctx.Clone(source); // components appear when the system returns
        ctx.Add(copy, vt::Visibility{false, true});
        vt::SetTimeScale(0.5f);
    }
    ctx.Each<FlowProbe>([&](FlowProbe& probe) {
        probe.delta = ctx.DeltaTime();
        probe.unscaled = ctx.UnscaledDeltaTime();
        probe.mesh = vt::FindMesh("Cube");
        probe.frames += 1;
        if (probe.frames == 3) {
            vt::ResetScene();
        }
    });
}

VT_GAME_MODULE(game) {
    game.Component<Template>();
    game.Component<FlowProbe>();
    game.System("Start", vt::Phase::Start, StartSystem);
    game.System("Flow", vt::Phase::Update, FlowSystem);
}
