# Spire — a first-person tower climber (sample game plan)

A small first-person shooter made only with the editor and the public SDK. The player climbs a tower from
the ground to the top by jumping between platforms and shoots explosive targets on the way. Everything is
built from simple shapes (boxes, cylinders, spheres, swept curves); there is no character model and no
weapon model, only a crosshair.

Two goals:

1. **Show off the engine:** use as many features as a real game can (listed per feature below).
2. **Test the developer path:** everything must be doable from the editor, the project files and
   `src/*.cpp` against `verteron/sdk.h`, without touching the engine or the SDK. Every place where this
   is not possible today is recorded in [Gaps](#gaps-what-a-developer-cannot-do-today) with the workaround
   the game uses.

## Gameplay

- **Goal:** reach the beacon at the top of the tower. The run time and the number of targets destroyed are
  shown at the end; destroying every target unlocks a "100 %" mark.
- **Movement:** WASD walks, the mouse looks around (pointer lock), Space jumps, Shift sprints. Falling
  below the current section's checkpoint respawns the player there.
- **Shooting:** the left mouse button fires a hitscan shot (a raycast) with a short cooldown. A hit target
  explodes: a particle burst, a flash of light, and a radial impulse that pushes nearby loose crates and
  the player (a rocket-jump-like boost is allowed and rewarded).
- **Targets:** glowing spheres in three kinds:
  - static (on walls);
  - moving along a curve (PathFollower);
  - "key" targets that open the way when shot (a gate rises or a bridge extends with an animation).
- **The tower** has four sections, each about 15 m high, a checkpoint at the start of each:
  1. **Courtyard:** a wide spiral ramp (CurveSweep) around the base, basic jumps, static targets.
  2. **Shaft:** platforms on the inner walls, moving platforms (kinematic bodies with Animator clips),
     targets on rails.
  3. **Crates:** loose dynamic crates and stacks to climb or blow away; a key target opens the next gate.
  4. **Crown:** narrow beams under an open sky, spinning rings to time jumps through (Spin), the beacon.

## Menus and settings

All menus are game UI entities (UiPanel, UiText, UiButton, UiSlider) in the same scene; the game code
shows one menu at a time with `vt::Visibility::hiddenInGame` on the menu roots.

- **Main menu** (the first screen; the camera slowly circles the tower behind it): title, Play,
  Settings, a one-line control hint.
- **In-game menu** (P, shown in the HUD's lower right corner; P again resumes): Resume, Restart from checkpoint,
  Settings, Main menu. While it is open the world is paused with `vt::SetTimeScale(0)`; the menu itself
  animates with `UnscaledDeltaTime()`. Restart and Main menu use `vt::ResetScene()`.
- **Settings** (shared by both menus): mouse sensitivity (slider), field of view (slider, 60–110°),
  invert Y (button toggling On/Off). The values apply at once and live in a global of the module, so they
  survive `ResetScene()` (not a page reload: persistent storage is M10).
- **HUD:** crosshair, timer, targets destroyed / total, a short "Checkpoint" message.

## Engine features shown

| Area | Used for |
|---|---|
| Scene, hierarchy, Outliner, Details, undo | building the tower; sections as groups |
| OBJ meshes and materials with relief: **cone step mapping** (`reliefMode` ConeStep, the default; not the linear search) with generated cone maps | brick and metal walls, floor plates |
| Lights: directional sun with shadows, point lights (clustered), spot lights; `vt::Light` from code | sky light, lamps at checkpoints, target glow, explosion flash (a light's intensity animated by code) |
| Curves and surfaces: CurveSweep, PathFollower, CurveRenderer | spiral ramp and railings, targets on rails, a visible guide line in the tutorial part |
| Keyframe animation (Animator, clips) | moving platforms, gates, the beacon |
| Spin (`vt::Spin` from code) | rotating rings in the Crown section, sped up when a key target is hit |
| Prefabs by `Clone`, `FindMesh` / `FindMaterial` | debris chunks and replacement targets copied from hidden templates |
| Game flow: `ResetScene`, `SetTimeScale` | restart and main menu, pause, a short slow motion on the last target |
| Physics (Jolt): rigid bodies, colliders, triggers, raycasts, contacts, impulses, gravity | player capsule, crates, checkpoint triggers, shooting, explosions, ground check |
| Input map and Input panel | Move X/Z, Look X/Y, Jump, Sprint, Fire, Menu actions with default bindings |
| Pointer lock, mouse axes | first-person look |
| Game UI | menus, settings, HUD |
| GPU particles | explosions (bursts), sparks on the beacon, dust on landing |
| Game code: components, systems, queries (also parallel), hot reload | all game logic; parallel queries for target animation |
| Camera component | first-person camera, main-menu orbit camera |
| Export | the finished game as a standalone ZIP |

## Game code structure (`src/`)

The game lives in `demos/spire` (a project folder: `src/`, `scenes/main.vtscene`, `settings/input.vtinput`,
`assets/`). The level is generated by `tools/spire/build_spire.py` (run with `python3 -I`): the scene, the
shapes (`assets/shapes/Spire.obj/.mtl`, metre UVs, a brick height map with cone step relief), the handrail
and rail curves and the platform, lift and beacon clips. The editor loads it with *File > Load demo > Spire*.
*File > Load demo > Spire GPU tests* loads it without one feature, to find what hangs a GPU: *No particles*,
*No game lights* (the copied templates have no light), *No relief* (no `disp` in the materials), *No shot
effects* (no templates: a shot spawns nothing) or *Minimal* (all of them, and no shadows). The HUD's bottom
left corner names the variant.

Small, one responsibility per file; components are plain data, systems do the work.

- `components.h`: `Game` (one entity: phase Menu / Playing / Paused / Finished, page, timer, targets,
  message), `Player` (speed, jump, yaw, pitch, grounded, coyote time, checkpoint), `Target` (kind, glow
  light, the entity it opens), `Checkpoint`, `Finish`, `Template` (explosion / debris), `Transient` (a
  cloned effect with its age), menu components (`MenuPage`, `MenuButton`, `SettingSlider`, `HudText`,
  `OrbitCamera`), the settings (module globals) and shared helpers.
- `game.cpp`: registration of components, input actions and systems in order (Start, Update, LateUpdate).
- `menu.cpp`: start of a run, phase switching (`SetTimeScale`, pointer lock), button handling, sliders,
  showing and hiding pages (`Visibility`), restart (`ResetScene`), the orbiting menu camera. P opens the
  in-game menu and P or the Resume button closes it; the lost pointer lock opens it too. The menu is not on
  Escape: while the pointer is locked the browser keeps Escape for itself, only releases the pointer, and the
  game never sees the key. Phase changes, button clicks, pointer requests and hits go to the log. The menu pages are children of a "Menus" group and the HUD of a "HUD" group (one eye hides
  them in the editor).
- `player.cpp`: look (mouse while locked, pitch clamp), movement (velocity set on the body from the input
  actions, sprint, air control, standing on moving platforms), ground check (five rays below the capsule),
  coyote jump, respawn below a kill height. The body has a rotation lock and gravity scale 2 (a quick fall;
  the jump speed 9 m/s keeps the jump about 2.06 m high).
- Shots: a muzzle flash (a cloned particle burst and flash light) and a tracer (a thin glowing rod moved by
  code to the hit point) from below the view; the hit itself is a raycast.
- `weapon.cpp`: fire, cooldown, raycast from the eye; explosions cloned from hidden templates (particle
  burst, a light faded by code, debris with a kick), radial impulse over rigid bodies, the target hidden
  and its collider removed, key targets start an Animator, slow motion on the last target.
- `level.cpp`: trigger contacts → checkpoint update and HUD message, the beacon finishes the run; the
  cloned effects' lifetime and the message timer.
- `hud.cpp`: timer, targets, messages, result (UiText).

Tests: `tests/demo/SpireTests.cpp` loads every file (all references resolve); the `game_spire` WebAssembly
fixture builds `src/` with the module flags and runs it with the scene from the main menu through Play and
walking to a Restart.

## Build plan

1. **Blockout** (editor only): tower sections from boxes and cylinders, spiral ramp, lights, checkpoints
   as triggers, input map. Check that Play with a free camera can reach the top.
2. **Player** (code): movement, look, jump, ground check, respawn. Tune in Play with hot reload.
3. **Shooting and targets:** raycast, explosions, particles, radial impulse, key targets with animated
   gates.
4. **Menus, HUD, settings, pause.**
5. **Dressing:** materials with relief, more lights, particles, moving targets, Spin rings.
6. **Export** and a run in a plain browser; record the time to finish and any engine problem found.

Each step ends with the editor's Play and notes for the gaps list below.

Not a gap: switching between the menu camera and the player camera works by toggling `vt::Camera::active`
(the active camera with the lowest entity index is used).

## Gaps: what a developer cannot do today

Found by reading `verteron/sdk.h` and `abi.h` (ABI 7, SDK 0.7.0) when the plan was written.

Closed by SDK 0.8.0 (module ABI 8), so the game needs no workaround for them:

| # | Was missing | Now |
|---|---|---|
| 1 | Visibility, MeshRenderer, Light and Spin were not in the SDK | `vt::Visibility`, `vt::MeshRenderer`, `vt::Light`, `vt::Spin` |
| 2 | no scene reload / restore from code | `vt::ResetScene()`: the scene as the game started, Start systems again |
| 3 | no mesh or material lookup, no prefab instantiation | `vt::FindMesh`, `vt::FindMaterial`, `SystemContext::Clone` (copies an entity with its subtree) |
| 4 | no pause or time scale for the engine | `vt::SetTimeScale` (physics, animation, path followers, spin, particles, DeltaTime), `UnscaledDeltaTime()` |
| 7 | no rotation lock on rigid bodies (the code reset the capsule's rotation every frame, which teleported it: leaning on the pillar it sank in) | `vt::RigidBody::lockRotation` (SDK 0.8.1); a character controller stays an M10 item |

Still open, planned for M10 (Architecture 20); the game works around them:

| # | Missing | Effect on this game | Workaround in the game |
|---|---|---|---|
| 5 | no persistent storage (settings, best time) | settings reset on a page reload | kept in module globals (they survive `ResetScene`) |
| 6 | no audio | silent shots and explosions | none |
| 8 | no overlap / shape queries | the explosion radius needs a query over all rigid bodies | iterate RigidBody + LocalTransform (fine at this size) |
| 9 | no text formatting helper for numbers (the module has no `printf`) | HUD numbers need code | a small `AppendNumber` in `components.h` |
