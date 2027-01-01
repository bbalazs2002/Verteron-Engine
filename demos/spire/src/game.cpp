// Spire: a first-person tower climber, the Verteron Engine sample game (docs/games/Spire.md).
// Climb the tower to the beacon at the top and shoot the explosive targets on the way.
//
// Files: components.h (data), menu.cpp (menus, pause, settings), player.cpp (movement and look), weapon.cpp
// (shooting, explosions), level.cpp (checkpoints, effects that expire), hud.cpp (texts), game.cpp
// (registration and the shared helpers).

#include "components.h"

namespace spire {

namespace {
Settings g_settings;
bool g_playAfterReset = false;
Actions g_actions;
} // namespace

Settings& CurrentSettings() { return g_settings; }
bool& PlayAfterReset() { return g_playAfterReset; }
const Actions& Input() { return g_actions; }

void ShowMessage(Game& game, const char* text, float seconds) {
    game.message.Set(text);
    game.messageTime = seconds;
}

void AppendNumber(char* out, size_t capacity, size_t& length, int32_t value, int32_t minDigits) {
    char digits[12];
    int32_t count = 0;
    uint32_t v = value < 0 ? static_cast<uint32_t>(-value) : static_cast<uint32_t>(value);
    do {
        digits[count++] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v != 0 && count < 11);
    while (count < minDigits && count < 11) {
        digits[count++] = '0';
    }
    if (value < 0 && length + 1 < capacity) {
        out[length++] = '-';
    }
    while (count > 0 && length + 1 < capacity) {
        out[length++] = digits[--count];
    }
    out[length] = '\0';
}

} // namespace spire

VT_GAME_MODULE(game) {
    using namespace spire;
    game.Component<Game>();
    game.Component<Player>();
    game.Component<Target>();
    game.Component<Checkpoint>();
    game.Component<Finish>();
    game.Component<Template>();
    game.Component<Transient>();
    game.Component<MenuPage>();
    game.Component<MenuButton>();
    game.Component<SettingSlider>();
    game.Component<HudText>();
    game.Component<OrbitCamera>();

    g_actions.moveX = game.Action("Move X");
    g_actions.moveZ = game.Action("Move Z");
    g_actions.jump = game.Action("Jump");
    g_actions.sprint = game.Action("Sprint");
    g_actions.fire = game.Action("Fire");
    g_actions.menu = game.Action("Menu");
    g_actions.resume = game.Action("Resume");

    game.System("Start", vt::Phase::Start, StartGame);
    game.System("Menu", vt::Phase::Update, MenuSystem);
    game.System("Player", vt::Phase::Update, PlayerSystem);
    game.System("Weapon", vt::Phase::Update, WeaponSystem);
    game.System("Checkpoints", vt::Phase::Update, CheckpointSystem);
    game.System("Transients", vt::Phase::Update, TransientSystem);
    game.System("HUD", vt::Phase::LateUpdate, HudSystem);
}
