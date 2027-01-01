// Spire: game phases, the main menu, the in-game menu (pause) and the settings page.
// The menus are game UI entities of the scene; a page shows when its root's Visibility allows it.

#include "components.h"

namespace spire {

namespace {

bool g_settingsOpen = false; // the settings page replaces the main or the pause page while open

bool PageShown(Phase phase, Page page) {
    switch (page) {
    case Page::Main: return phase == Phase::Menu && !g_settingsOpen;
    case Page::Pause: return phase == Phase::Paused && !g_settingsOpen;
    case Page::Settings: return (phase == Phase::Menu || phase == Phase::Paused) && g_settingsOpen;
    case Page::Hud: return phase != Phase::Menu;
    case Page::Finished: return phase == Phase::Finished;
    }
    return false;
}

void ShowPages(vt::SystemContext& ctx, Phase phase) {
    ctx.EachWithEntity<const MenuPage>([&](vt::Entity e, const MenuPage& page) {
        const bool hidden = !PageShown(phase, static_cast<Page>(page.page));
        const vt::Visibility* current = ctx.Read<vt::Visibility>(e);
        if (current == nullptr) {
            ctx.Add(e, vt::Visibility{false, hidden});
        } else if (current->hiddenInGame != hidden) {
            ctx.Get<vt::Visibility>(e)->hiddenInGame = hidden; // written only on a change: no UI relayout otherwise
        }
    });
}

void UseCameras(vt::SystemContext& ctx, Phase phase) {
    const bool menu = phase == Phase::Menu;
    ctx.Each<const OrbitCamera, vt::Camera>([&](const OrbitCamera&, vt::Camera& camera) { camera.active = menu; });
    ctx.Each<const Player>([&](const Player& player) {
        if (vt::Camera* camera = ctx.Get<vt::Camera>(player.eye)) {
            camera->active = !menu;
            camera->fovDegrees = CurrentSettings().fieldOfView;
        }
    });
}

} // namespace

// Enters a phase: pages, cameras, time scale and the pointer lock follow it.
void SetPhase(vt::SystemContext& ctx, Game& game, Phase phase) {
    game.phase = static_cast<int32_t>(phase);
    if (phase != Phase::Paused && phase != Phase::Menu) {
        g_settingsOpen = false;
    }
    vt::SetTimeScale(phase == Phase::Paused ? 0.0f : 1.0f);
    vt::LockPointer(phase == Phase::Playing);
    game.wasLocked = false;
    game.menuBlock = phase == Phase::Paused ? 0.3f : 0.0f;
    ShowPages(ctx, phase);
    UseCameras(ctx, phase);
}

void Respawn(vt::SystemContext& ctx, vt::Entity player) {
    const Player* p = ctx.Read<Player>(player);
    vt::LocalTransform* transform = ctx.Get<vt::LocalTransform>(player);
    if (p == nullptr || transform == nullptr) {
        return;
    }
    transform->position = p->respawn;
    transform->rotation = vt::quat{};
    vt::SetVelocity(player, vt::vec3{});
}

void StartGame(vt::SystemContext& ctx) {
    const vt::Entity gameEntity = First<Game>(ctx);
    Game* game = ctx.Get<Game>(gameEntity);
    if (game == nullptr) {
        vt::LogError("Spire: the scene has no spire::Game entity");
        return;
    }
    game->total = 0;
    ctx.Each<const Target>([&](const Target& target) { game->total += target.alive ? 1 : 0; });
    // Templates are only copied, never shown.
    ctx.EachWithEntity<const Template>([&](vt::Entity e, const Template&) {
        if (ctx.Has<vt::Visibility>(e)) {
            ctx.Get<vt::Visibility>(e)->hiddenInGame = true;
        } else {
            ctx.Add(e, vt::Visibility{false, true});
        }
    });
    const bool play = PlayAfterReset();
    PlayAfterReset() = false;
    g_settingsOpen = false;
    SetPhase(ctx, *game, play ? Phase::Playing : Phase::Menu);
    if (play) {
        ShowMessage(*game, "Climb to the beacon!");
    }
}

void MenuSystem(vt::SystemContext& ctx) {
    Game* game = ctx.Get<Game>(First<Game>(ctx));
    if (game == nullptr) {
        return;
    }
    const auto phase = static_cast<Phase>(game->phase);
    Settings& settings = CurrentSettings();

    // Buttons (the engine sets `clicked` for one frame before the game's systems run).
    bool openSettings = false;
    bool closeSettings = false;
    int32_t pressed = -1;
    ctx.Each<const MenuButton, const vt::UiButton>([&](const MenuButton& button, const vt::UiButton& ui) {
        if (ui.clicked) {
            pressed = button.action;
        }
    });
    if (pressed >= 0) {
        vt::Log("Spire: button %d clicked", pressed);
    }
    switch (static_cast<ButtonAction>(pressed)) {
    case ButtonAction::Play:
        SetPhase(ctx, *game, Phase::Playing);
        ShowMessage(*game, "Climb to the beacon!");
        break;
    case ButtonAction::Settings: openSettings = true; break;
    case ButtonAction::Back: closeSettings = true; break;
    case ButtonAction::Resume:
        vt::Log("Spire: resumed (Resume button)");
        SetPhase(ctx, *game, Phase::Playing);
        break;
    case ButtonAction::Respawn:
        Respawn(ctx, First<Player>(ctx));
        SetPhase(ctx, *game, Phase::Playing);
        break;
    case ButtonAction::Restart:
        PlayAfterReset() = true;
        vt::ResetScene(); // after this frame: the scene as it was at the start, then StartGame again
        break;
    case ButtonAction::MainMenu:
        PlayAfterReset() = false;
        vt::ResetScene();
        break;
    case ButtonAction::InvertY: settings.invertY = !settings.invertY; break;
    default: break;
    }

    // Pause: the menu action (P), or the lost pointer lock. The menu is not on Escape: while the pointer is locked
    // the browser keeps Escape for itself and only releases the pointer (which pauses here too). The Resume action
    // (P) and the Resume button play on; in the settings the menu action goes back to the pause menu.
    const bool locked = vt::PointerLocked();
    game->menuBlock = vt::Max(0.0f, game->menuBlock - ctx.UnscaledDeltaTime());
    if (phase == Phase::Playing && (Input().menu.Pressed() || (game->wasLocked && !locked))) {
        vt::Log("Spire: paused (%s)", Input().menu.Pressed() ? "menu key" : "the browser released the pointer");
        SetPhase(ctx, *game, Phase::Paused);
    } else if (phase == Phase::Paused && game->menuBlock <= 0.0f) {
        if (g_settingsOpen && Input().menu.Pressed()) {
            closeSettings = true;
        } else if (!g_settingsOpen && Input().resume.Pressed()) {
            vt::Log("Spire: resumed (Resume key)");
            SetPhase(ctx, *game, Phase::Playing);
        }
    }
    if (static_cast<Phase>(game->phase) == Phase::Playing) {
        game->wasLocked = locked;
    }
    if (openSettings || closeSettings) {
        g_settingsOpen = openSettings;
        ShowPages(ctx, static_cast<Phase>(game->phase));
    }

    // Settings: the sliders change them; otherwise they show the current values (also after a reset).
    ctx.Each<const SettingSlider, vt::UiSlider>([&](const SettingSlider& which, vt::UiSlider& slider) {
        float& value = which.setting == static_cast<int32_t>(SliderSetting::Sensitivity) ? settings.sensitivity
                                                                                          : settings.fieldOfView;
        if (slider.changed) {
            value = slider.value;
        } else if (slider.value != value && !slider.dragging) {
            slider.value = value;
        }
    });
    ctx.Each<const MenuButton, vt::UiText>([&](const MenuButton& button, vt::UiText& text) {
        if (button.action == static_cast<int32_t>(ButtonAction::InvertY)) {
            const char* label = settings.invertY ? "Invert Y: On" : "Invert Y: Off";
            if (!SameText(text.text.CStr(), label)) {
                text.text.Set(label);
            }
        }
    });
    UseCameras(ctx, static_cast<Phase>(game->phase));

    // The main menu's camera circles the tower (real time: it also turns while the world is paused).
    if (static_cast<Phase>(game->phase) == Phase::Menu) {
        ctx.Each<OrbitCamera, vt::LocalTransform>([&](OrbitCamera& orbit, vt::LocalTransform& transform) {
            orbit.angle += orbit.speed * ctx.UnscaledDeltaTime();
            transform.position = orbit.lookAt + vt::vec3(vt::Sin(orbit.angle) * orbit.radius, orbit.height - orbit.lookAt.y,
                                                         vt::Cos(orbit.angle) * orbit.radius);
            transform.rotation = vt::LookRotation(orbit.lookAt - transform.position, vt::vec3(0.0f, 1.0f, 0.0f));
        });
    }
}

} // namespace spire
