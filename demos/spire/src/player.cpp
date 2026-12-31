// Spire: the first-person player. A dynamic capsule body with a rotation lock (it never tips over); the child
// "Eye" holds the camera and turns with the mouse. Walking sets the horizontal velocity, jumping the vertical one.

#include "components.h"

namespace spire {

namespace {

constexpr float kMaxPitch = 85.0f * kDegrees;
constexpr float kCoyoteSeconds = 0.12f; // a jump is still allowed this long after leaving an edge

struct Ground {
    bool hit = false;
    vt::vec3 velocity; // of a moving (kinematic) platform under the player
};

// Rays down from just below the capsule (the centre and four points around it).
Ground FindGround(vt::SystemContext& ctx, vt::vec3 position, const vt::Collider& collider) {
    const float half = collider.height * 0.5f + collider.radius;
    const vt::vec3 base = position + collider.offset - vt::vec3(0.0f, half - 0.05f, 0.0f);
    const float spread = collider.radius * 0.7f;
    const vt::vec3 offsets[] = {{0, 0, 0}, {spread, 0, 0}, {-spread, 0, 0}, {0, 0, spread}, {0, 0, -spread}};
    Ground ground;
    for (const vt::vec3& offset : offsets) {
        // Start inside the capsule's bottom cap is not allowed (the ray would hit the player): start under it.
        const vt::vec3 origin = base + offset - vt::vec3(0.0f, 0.1f, 0.0f);
        const vt::RayHit hit = vt::Raycast(origin, vt::vec3(0.0f, -1.0f, 0.0f), 0.2f);
        if (hit.hit) {
            ground.hit = true;
            const vt::RigidBody* body = ctx.Read<vt::RigidBody>(hit.entity);
            if (body != nullptr && body->motion == static_cast<uint32_t>(vt::BodyMotion::Kinematic)) {
                ground.velocity = vt::Velocity(hit.entity);
                ground.velocity.y = 0.0f;
            }
            return ground;
        }
    }
    return ground;
}

} // namespace

void PlayerSystem(vt::SystemContext& ctx) {
    const Game* game = ctx.Read<Game>(First<Game>(ctx));
    if (game == nullptr || static_cast<Phase>(game->phase) != Phase::Playing) {
        return;
    }
    const float dt = ctx.DeltaTime();
    if (dt <= 0.0f) {
        return;
    }
    const Settings& settings = CurrentSettings();
    const Actions& input = Input();
    ctx.EachWithEntity<Player, vt::LocalTransform>([&](vt::Entity e, Player& p, vt::LocalTransform& t) {
        // Look: mouse movement while the pointer is locked.
        if (vt::PointerLocked()) {
            const vt::vec2 d = vt::MouseDelta();
            const float turn = settings.sensitivity * kDegrees;
            p.yaw -= d.x * turn;
            p.pitch = vt::Clamp(p.pitch - d.y * turn * (settings.invertY ? -1.0f : 1.0f), -kMaxPitch, kMaxPitch);
        }
        // The body stays upright by its rotation lock (RigidBody::lockRotation): writing its rotation here would
        // teleport it every frame, and a capsule turned upright while leaning on a wall sinks into the wall.
        if (vt::LocalTransform* eye = ctx.Get<vt::LocalTransform>(p.eye)) {
            eye->position = vt::vec3(0.0f, p.eyeHeight, 0.0f);
            eye->rotation = vt::AngleAxis(p.yaw, vt::vec3(0, 1, 0)) * vt::AngleAxis(p.pitch, vt::vec3(1, 0, 0));
        }

        const vt::Collider* collider = ctx.Read<vt::Collider>(e);
        if (collider == nullptr) {
            return;
        }
        vt::vec3 velocity = vt::Velocity(e);
        const Ground ground = FindGround(ctx, t.position, *collider);
        p.grounded = ground.hit && velocity.y <= 1.5f;
        p.coyote = p.grounded ? 0.0f : p.coyote + dt;

        // Walk relative to where the player looks (the camera looks along -Z).
        const vt::vec3 forward(-vt::Sin(p.yaw), 0.0f, -vt::Cos(p.yaw));
        const vt::vec3 right(vt::Cos(p.yaw), 0.0f, -vt::Sin(p.yaw));
        vt::vec3 move = right * input.moveX.Value() + forward * input.moveZ.Value();
        if (vt::Length(move) > 1.0f) {
            move = vt::Normalize(move);
        }
        const float speed = input.sprint.Down() ? p.sprintSpeed : p.walkSpeed;
        const vt::vec3 wanted = move * speed + ground.velocity;
        if (p.grounded) {
            velocity.x = wanted.x;
            velocity.z = wanted.z;
        } else {
            // In the air the player only steers a little, so explosion boosts carry.
            const float k = vt::Clamp(p.airControl * 8.0f * dt, 0.0f, 1.0f);
            velocity.x += (wanted.x - velocity.x) * k;
            velocity.z += (wanted.z - velocity.z) * k;
        }
        if (input.jump.Pressed() && p.coyote < kCoyoteSeconds) {
            velocity.y = p.jumpSpeed;
            p.coyote = kCoyoteSeconds; // one jump per take-off
            p.grounded = false;
        }
        vt::SetVelocity(e, velocity);
        p.fireCooldown = vt::Max(0.0f, p.fireCooldown - dt);

        if (t.position.y < p.killHeight) {
            Respawn(ctx, e);
        }
    });
}

} // namespace spire
