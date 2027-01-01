// Spire: shooting and explosions. A shot is a raycast from the eye; a target that is hit explodes: an effect
// copied from the hidden explosion template (particle burst and a fading light), debris copied from the debris
// template, and a radial impulse on the dynamic bodies around it (the player too: explosion jumps).

#include "components.h"

namespace spire {

namespace {

constexpr float kFireInterval = 0.18f;
constexpr float kRange = 150.0f;
constexpr float kTracerSpeed = 90.0f; // m/s: visible for a few frames on the way
constexpr int32_t kDebrisPieces = 5;

vt::Entity FindTemplate(vt::SystemContext& ctx, TemplateKind kind) {
    vt::Entity found;
    ctx.EachWithEntity<const Template>([&](vt::Entity e, const Template& t) {
        if (!found && t.kind == static_cast<int32_t>(kind)) {
            found = e;
        }
    });
    return found;
}

// A copy of a template at `position` (turned by `rotation` when given), shown, with a Transient that ends it.
vt::Entity Spawn(vt::SystemContext& ctx, vt::Entity templ, vt::vec3 position, Transient transient,
                 const vt::quat* rotation = nullptr) {
    const vt::Entity copy = ctx.Clone(templ);
    if (!copy) {
        return copy;
    }
    vt::LocalTransform transform;
    if (const vt::LocalTransform* source = ctx.Read<vt::LocalTransform>(templ)) {
        transform = *source;
    }
    transform.position = position;
    if (rotation != nullptr) {
        transform.rotation = *rotation;
    }
    ctx.Add(copy, transform); // replaces the copied value (the copy's components appear after this system)
    ctx.Add(copy, vt::Visibility{false, false});
    ctx.Remove<Template>(copy);
    ctx.Add(copy, transient);
    return copy;
}

// The shot seen from outside the eye: a muzzle flash below and right of the view, and a tracer flying from there
// to where the crosshair points.
void ShotEffects(vt::SystemContext& ctx, vt::vec3 eyeWorld, const vt::quat& look, vt::vec3 target) {
    const vt::vec3 forward = look * vt::vec3(0.0f, 0.0f, -1.0f);
    const vt::vec3 muzzle = eyeWorld + look * vt::vec3(0.22f, -0.18f, -0.55f);
    const vt::vec3 path = target - muzzle;
    const float distance = vt::Length(path);
    const vt::vec3 direction = distance > 0.01f ? path / distance : forward;
    const vt::quat along = vt::LookRotation(direction, vt::vec3(0.0f, 1.0f, 0.0f)); // -Z along the shot
    if (const vt::Entity flash = FindTemplate(ctx, TemplateKind::MuzzleFlash)) {
        Transient life;
        life.life = 0.25f;
        life.fade = 0.08f;
        if (const vt::Light* light = ctx.Read<vt::Light>(flash)) {
            life.lightStart = light->intensity;
        }
        // The emitter sprays along its +Y: turn +Y onto the shot direction.
        const vt::quat spray = along * vt::AngleAxis(-vt::kPi * 0.5f, vt::vec3(1.0f, 0.0f, 0.0f));
        const vt::Entity effect = Spawn(ctx, flash, muzzle, life, &spray);
        if (const vt::ParticleEmitter* emitter = ctx.Read<vt::ParticleEmitter>(flash)) {
            vt::ParticleEmitter burst = *emitter;
            burst.burst = 24;
            ctx.Add(effect, burst);
        }
    }
    if (const vt::Entity tracer = FindTemplate(ctx, TemplateKind::Tracer); tracer && distance > 1.0f) {
        Transient life;
        life.velocity = direction * kTracerSpeed;
        life.life = (distance - 0.7f) / kTracerSpeed; // gone as its front reaches the target
        Spawn(ctx, tracer, muzzle + direction * 0.7f, life, &along);
    }
}

float Hash(int32_t i) { // a cheap repeatable pseudo-random number in [0, 1)
    uint32_t x = static_cast<uint32_t>(i) * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    return static_cast<float>((x >> 22u) ^ x) / 4294967296.0f;
}

} // namespace

void ExplodeTarget(vt::SystemContext& ctx, vt::Entity targetEntity, vt::vec3 point) {
    Target* target = ctx.Get<Target>(targetEntity);
    Game* game = ctx.Get<Game>(First<Game>(ctx));
    if (target == nullptr || !target->alive || game == nullptr) {
        return;
    }
    target->alive = false;
    game->destroyed += 1;
    const vt::LocalTransform* transform = ctx.Read<vt::LocalTransform>(targetEntity);
    const vt::vec3 center = transform != nullptr ? transform->position : point;

    // The target disappears: hidden, no longer solid, no longer moving.
    if (vt::Visibility* visibility = ctx.Get<vt::Visibility>(targetEntity)) {
        visibility->hiddenInGame = true;
    } else {
        ctx.Add(targetEntity, vt::Visibility{false, true});
    }
    if (vt::Light* glow = ctx.Get<vt::Light>(targetEntity)) {
        glow->intensity = 0.0f;
    }
    ctx.Remove<vt::Collider>(targetEntity);
    ctx.Remove<vt::PathFollower>(targetEntity);

    // Effect: particle burst and a flash that fades.
    if (const vt::Entity templ = FindTemplate(ctx, TemplateKind::Explosion)) {
        Transient life;
        life.life = 2.0f;
        if (const vt::Light* light = ctx.Read<vt::Light>(templ)) {
            life.lightStart = light->intensity;
        }
        const vt::Entity effect = Spawn(ctx, templ, center, life);
        if (const vt::ParticleEmitter* emitter = ctx.Read<vt::ParticleEmitter>(templ)) {
            vt::ParticleEmitter burst = *emitter;
            burst.burst = 160;
            ctx.Add(effect, burst);
        }
    }
    // Debris: small dynamic cubes thrown outwards (the impulse once their bodies exist).
    if (const vt::Entity templ = FindTemplate(ctx, TemplateKind::Debris)) {
        for (int32_t i = 0; i < kDebrisPieces; ++i) {
            const float angle = (static_cast<float>(i) + Hash(game->destroyed * 31 + i)) * 2.0f * vt::kPi / kDebrisPieces;
            const vt::vec3 out(vt::Cos(angle), 0.6f + Hash(i * 7 + game->destroyed), vt::Sin(angle));
            Transient life;
            life.life = 3.5f;
            life.kick = out * 2.5f;
            Spawn(ctx, templ, center + out * 0.3f, life);
        }
    }
    // Radial impulse: every dynamic body nearby (crates, debris, the player) gets pushed away.
    ctx.EachWithEntity<const vt::RigidBody, const vt::LocalTransform>(
        [&](vt::Entity e, const vt::RigidBody& body, const vt::LocalTransform& t) {
            if (body.motion != static_cast<uint32_t>(vt::BodyMotion::Dynamic)) {
                return;
            }
            const vt::vec3 d = t.position - center;
            const float distance = vt::Length(d);
            if (distance >= target->radius) {
                return;
            }
            const vt::vec3 direction = distance > 0.01f ? d / distance : vt::vec3(0.0f, 1.0f, 0.0f);
            const float speed = target->impulse * (1.0f - distance / target->radius);
            vt::AddImpulse(e, (direction + vt::vec3(0.0f, 0.35f, 0.0f)) * (speed * body.mass));
        });

    // Key targets open the way: their Animator plays (a bridge extends, a gate rises).
    if (target->kind == static_cast<int32_t>(TargetKind::Key)) {
        if (vt::Animator* animator = ctx.Get<vt::Animator>(target->opens)) {
            animator->time = 0.0f;
            animator->playing = true;
        }
        ShowMessage(*game, "Something moved...");
    } else {
        ShowMessage(*game, "Target destroyed", 1.2f);
    }
    if (game->destroyed == game->total) {
        game->slowMotion = 1.2f; // the last target: a moment of slow motion
        ShowMessage(*game, "Every target destroyed!");
    }
}

void WeaponSystem(vt::SystemContext& ctx) {
    const Game* game = ctx.Read<Game>(First<Game>(ctx));
    if (game == nullptr || static_cast<Phase>(game->phase) != Phase::Playing || !Input().fire.Pressed()) {
        return;
    }
    if (!vt::PointerLocked()) {
        vt::Log("Spire: the click asks for the pointer (no shot)");
        vt::LockPointer(true); // the first click (after the browser released it) takes the pointer again
        return;
    }
    const vt::Entity playerEntity = First<Player>(ctx);
    Player* player = ctx.Get<Player>(playerEntity);
    const vt::LocalTransform* body = ctx.Read<vt::LocalTransform>(playerEntity);
    const vt::LocalTransform* eye = player != nullptr ? ctx.Read<vt::LocalTransform>(player->eye) : nullptr;
    if (player == nullptr || body == nullptr || eye == nullptr || player->fireCooldown > 0.0f) {
        return;
    }
    player->fireCooldown = kFireInterval;
    const vt::vec3 direction = eye->rotation * vt::vec3(0.0f, 0.0f, -1.0f);
    const vt::vec3 eyeWorld = body->position + eye->position; // the body never turns (rotation lock)
    const vt::vec3 origin = eyeWorld + direction * 0.6f;      // outside the player's capsule
    const vt::RayHit hit = vt::Raycast(origin, direction, kRange);
    ShotEffects(ctx, eyeWorld, eye->rotation, hit.hit ? hit.point : origin + direction * kRange);
    if (!hit.hit) {
        return;
    }
    if (const Target* target = ctx.Read<Target>(hit.entity); target != nullptr && target->alive) {
        vt::Log("Spire: shot hit a target");
        ExplodeTarget(ctx, hit.entity, hit.point);
    } else {
        vt::AddImpulse(hit.entity, direction * 4.0f); // crates react to shots (static bodies ignore it)
    }
}

} // namespace spire
