#pragma once
// Spire: the components and shared state of the game (docs/games/Spire.md). Components are plain data; the
// systems in the other files do the work.

#include <verteron/sdk.h>

namespace spire {

enum class Phase : int32_t { Menu = 0, Playing = 1, Paused = 2, Finished = 3 };
enum class Page : int32_t { Main = 0, Pause = 1, Settings = 2, Hud = 3, Finished = 4 };
enum class ButtonAction : int32_t {
    Play = 0,
    Settings = 1,
    Resume = 2,
    Restart = 3,
    MainMenu = 4,
    Back = 5,
    InvertY = 6,
    Respawn = 7,
};
enum class SliderSetting : int32_t { Sensitivity = 0, FieldOfView = 1 };
enum class HudField : int32_t { Timer = 0, Targets = 1, Message = 2, Result = 3 };
enum class TargetKind : int32_t { Static = 0, Rail = 1, Key = 2 };
enum class TemplateKind : int32_t { Explosion = 0, Debris = 1, MuzzleFlash = 2, Tracer = 3 };

// The run (one entity in the scene). Reset with the scene by ResetScene.
struct Game {
    int32_t phase = 0;     // Phase
    float time = 0.0f;     // run time in seconds
    int32_t destroyed = 0; // targets destroyed
    int32_t total = 0;     // targets in the level (counted at start)
    float messageTime = 0.0f;
    vt::String<48> message;
    float slowMotion = 0.0f; // seconds of slow motion left (real time)
    bool wasLocked = false;  // the pointer was locked last frame (losing the lock pauses the game)
    float menuBlock = 0.0f;  // real seconds in which the menu key does not resume (the Escape that paused)
};

// The player: a capsule body; its child "Eye" holds the camera.
struct Player {
    float walkSpeed = 5.5f;
    float sprintSpeed = 8.5f;
    float jumpSpeed = 9.0f; // with the body's gravity scale 2: about 2.06 m high
    float airControl = 0.3f; // share of the wanted velocity applied per second in the air
    float eyeHeight = 0.7f;
    float yaw = 0.0f;   // radians
    float pitch = 0.0f; // radians
    bool grounded = false;
    float coyote = 0.0f; // seconds since the ground was last touched
    float fireCooldown = 0.0f;
    vt::vec3 respawn{0.0f, 1.5f, 0.0f};
    int32_t checkpoint = 0;
    float killHeight = -20.0f; // below this the player respawns
    vt::Entity eye;
};

// A target: explodes when shot. Key targets start the Animator of `opens` (a bridge, a gate).
struct Target {
    int32_t kind = 0; // TargetKind
    float radius = 5.0f;   // explosion: bodies within get pushed
    float impulse = 10.0f; // at the centre, falling off to 0 at the radius
    vt::Entity opens;
    bool alive = true;
};

// A checkpoint trigger: touching it moves the player's respawn point to `spawn`.
struct Checkpoint {
    int32_t index = 0;
    vt::vec3 spawn;
    vt::String<32> label;
};

// The beacon's trigger at the top: touching it finishes the run.
struct Finish {
    bool reached = false;
};

// Hidden templates that the game clones (explosion effect, debris chunk, muzzle flash, tracer).
struct Template {
    int32_t kind = 0; // TemplateKind
};

// A clone that lives for a while (effects, debris, tracers), then is destroyed.
struct Transient {
    float age = 0.0f;
    float life = 1.0f;
    float lightStart = 0.0f; // the light's intensity at age 0, fading to 0 within `fade` seconds (flashes)
    float fade = 0.6f;
    vt::vec3 kick;           // an impulse given once the body exists (debris: the frame after the copy)
    bool kicked = false;
    vt::vec3 velocity;       // moved by code (tracers have no body)
};

// UI: a menu page root (shown when its page is current), a button and a settings slider.
struct MenuPage {
    int32_t page = 0; // Page
};
struct MenuButton {
    int32_t action = 0; // ButtonAction
};
struct SettingSlider {
    int32_t setting = 0; // SliderSetting
};
struct HudText {
    int32_t field = 0; // HudField
};

// The camera behind the main menu: circles the tower.
struct OrbitCamera {
    float angle = 0.0f;
    float radius = 34.0f;
    float height = 26.0f;
    float speed = 0.12f; // radians per second
    vt::vec3 lookAt{0.0f, 24.0f, 0.0f};
};

// Settings live in the module (not in the scene) so that they survive ResetScene.
struct Settings {
    float sensitivity = 0.12f; // degrees per pixel
    float fieldOfView = 75.0f;
    bool invertY = false;
};
Settings& CurrentSettings();
// What the next start after ResetScene does: false = the main menu, true = play at once (Restart).
bool& PlayAfterReset();

// Input actions (the project's input map, settings/input.vtinput).
struct Actions {
    vt::Action moveX, moveZ, jump, sprint, fire, menu, resume;
};
const Actions& Input();

// Helpers shared by the systems.
// The first entity with a T (the scene has one Game, one Player, ...), or a null entity.
template <typename T>
vt::Entity First(vt::SystemContext& ctx) {
    vt::Entity found;
    ctx.EachWithEntity<const T>([&](vt::Entity e, const T&) {
        if (!found) {
            found = e;
        }
    });
    return found;
}
// Enters a game phase: menu pages, cameras, time scale and the pointer lock follow it (menu.cpp).
void SetPhase(vt::SystemContext& ctx, Game& game, Phase phase);
// True if two zero-terminated texts are equal (the module has no strcmp: only the allowed imports).
inline bool SameText(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}
// Moves the player to its respawn point and stops it.
void Respawn(vt::SystemContext& ctx, vt::Entity player);
void ShowMessage(Game& game, const char* text, float seconds = 2.5f);
void AppendNumber(char* out, size_t capacity, size_t& length, int32_t value, int32_t minDigits = 1);
inline constexpr float kDegrees = vt::kPi / 180.0f;

// Systems (registered in game.cpp, in this order).
void StartGame(vt::SystemContext& ctx);
void MenuSystem(vt::SystemContext& ctx);
void PlayerSystem(vt::SystemContext& ctx);
void WeaponSystem(vt::SystemContext& ctx);
void TransientSystem(vt::SystemContext& ctx);
void CheckpointSystem(vt::SystemContext& ctx);
void HudSystem(vt::SystemContext& ctx);

// Explodes a target (weapon.cpp calls it on a hit).
void ExplodeTarget(vt::SystemContext& ctx, vt::Entity target, vt::vec3 point);

} // namespace spire

VT_COMPONENT(spire::Game, 1, VT_FIELD(phase, vt::EnumNames("Menu\0Playing\0Paused\0Finished\0")), VT_FIELD(time),
             VT_FIELD(destroyed), VT_FIELD(total), VT_FIELD(messageTime), VT_FIELD(message), VT_FIELD(slowMotion),
             VT_FIELD(wasLocked), VT_FIELD(menuBlock));
VT_COMPONENT(spire::Player, 1, VT_FIELD(walkSpeed, vt::Range(0.f, 30.f)), VT_FIELD(sprintSpeed, vt::Range(0.f, 30.f)),
             VT_FIELD(jumpSpeed, vt::Range(0.f, 30.f)), VT_FIELD(airControl, vt::Range(0.f, 1.f)),
             VT_FIELD(eyeHeight, vt::Range(0.f, 2.f)), VT_FIELD(yaw), VT_FIELD(pitch), VT_FIELD(grounded),
             VT_FIELD(coyote), VT_FIELD(fireCooldown), VT_FIELD(respawn), VT_FIELD(checkpoint),
             VT_FIELD(killHeight), VT_FIELD(eye));
VT_COMPONENT(spire::Target, 1, VT_FIELD(kind, vt::EnumNames("Static\0Rail\0Key\0")),
             VT_FIELD(radius, vt::Range(0.f, 50.f)), VT_FIELD(impulse, vt::Range(0.f, 100.f)), VT_FIELD(opens),
             VT_FIELD(alive));
VT_COMPONENT(spire::Checkpoint, 1, VT_FIELD(index), VT_FIELD(spawn), VT_FIELD(label));
VT_COMPONENT(spire::Finish, 1, VT_FIELD(reached));
VT_COMPONENT(spire::Template, 1, VT_FIELD(kind, vt::EnumNames("Explosion\0Debris\0Muzzle flash\0Tracer\0")));
VT_COMPONENT(spire::Transient, 1, VT_FIELD(age), VT_FIELD(life), VT_FIELD(lightStart), VT_FIELD(fade), VT_FIELD(kick),
             VT_FIELD(kicked), VT_FIELD(velocity));
VT_COMPONENT(spire::MenuPage, 1, VT_FIELD(page, vt::EnumNames("Main\0Pause\0Settings\0Hud\0Finished\0")));
VT_COMPONENT(spire::MenuButton, 1,
             VT_FIELD(action, vt::EnumNames("Play\0Settings\0Resume\0Restart\0Main menu\0Back\0Invert Y\0Respawn\0")));
VT_COMPONENT(spire::SettingSlider, 1, VT_FIELD(setting, vt::EnumNames("Sensitivity\0Field of view\0")));
VT_COMPONENT(spire::HudText, 1, VT_FIELD(field, vt::EnumNames("Timer\0Targets\0Message\0Result\0")));
VT_COMPONENT(spire::OrbitCamera, 1, VT_FIELD(angle), VT_FIELD(radius), VT_FIELD(height), VT_FIELD(speed),
             VT_FIELD(lookAt));
