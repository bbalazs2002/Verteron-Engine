// Spire: checkpoints, the finish, and the effects that expire (explosions, debris, slow motion, messages).

#include "components.h"

namespace spire {

void CheckpointSystem(vt::SystemContext& ctx) {
    Game* game = ctx.Get<Game>(First<Game>(ctx));
    const vt::Entity playerEntity = First<Player>(ctx);
    Player* player = ctx.Get<Player>(playerEntity);
    if (game == nullptr || player == nullptr || static_cast<Phase>(game->phase) != Phase::Playing) {
        return;
    }
    vt::ForEachContact([&](const vt::Contact& contact) {
        const vt::Entity other = contact.Other(playerEntity);
        if (!contact.begin || !other) {
            return;
        }
        if (const Checkpoint* checkpoint = ctx.Read<Checkpoint>(other); checkpoint != nullptr &&
                                                                         checkpoint->index > player->checkpoint) {
            player->checkpoint = checkpoint->index;
            player->respawn = checkpoint->spawn;
            // The crates section ends at a gap that only the lift stone bridges: say how to raise it.
            ShowMessage(*game, checkpoint->index == 2 ? "Checkpoint! Shoot the blue target for the lift" : checkpoint->label.CStr(),
                        checkpoint->index == 2 ? 5.0f : 2.5f);
        }
        if (Finish* finish = ctx.Get<Finish>(other); finish != nullptr && !finish->reached) {
            finish->reached = true;
            SetPhase(ctx, *game, Phase::Finished);
            ShowMessage(*game, game->destroyed == game->total ? "The top! Every target, too." : "You reached the top!", 6.0f);
        }
    });
}

void TransientSystem(vt::SystemContext& ctx) {
    Game* game = ctx.Get<Game>(First<Game>(ctx));
    if (game == nullptr) {
        return;
    }
    const float real = ctx.UnscaledDeltaTime();
    const float dt = ctx.DeltaTime();
    const auto phase = static_cast<Phase>(game->phase);
    if (phase == Phase::Playing) {
        game->time += dt;
    }
    if (phase != Phase::Paused) {
        game->messageTime = vt::Max(0.0f, game->messageTime - real);
    }
    // Slow motion counts real time; it never overrides the pause.
    if (game->slowMotion > 0.0f && phase == Phase::Playing) {
        game->slowMotion = vt::Max(0.0f, game->slowMotion - real);
        vt::SetTimeScale(game->slowMotion > 0.0f ? 0.3f : 1.0f);
    }

    ctx.EachWithEntity<Transient>([&](vt::Entity e, Transient& t) {
        if (!t.kicked) {
            t.kicked = vt::Length(t.kick) == 0.0f || vt::AddImpulse(e, t.kick * 1.0f); // true once the body exists
        }
        t.age += dt;
        if (vt::Length(t.velocity) > 0.0f) {
            if (vt::LocalTransform* transform = ctx.Get<vt::LocalTransform>(e)) {
                transform->position += t.velocity * dt;
            }
        }
        if (t.lightStart > 0.0f) {
            if (vt::Light* light = ctx.Get<vt::Light>(e)) {
                const float k = vt::Clamp(1.0f - t.age / vt::Max(t.fade, 0.01f), 0.0f, 1.0f); // a short flash
                light->intensity = t.lightStart * k * k;
            }
        }
        if (t.age >= t.life) {
            ctx.Destroy(e);
        }
    });
}

} // namespace spire
