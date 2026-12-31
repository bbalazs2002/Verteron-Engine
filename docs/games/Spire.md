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
shows one menu at a time by moving the others off screen (see the gaps).

- **Main menu** (the first screen; the camera slowly circles the tower behind it): title, Play,
  Settings, a one-line control hint.
- **In-game menu** (Escape, which also releases the pointer lock): Resume, Restart from checkpoint,
  Settings, Main menu. While it is open the game is paused (see the gaps for physics).
- **Settings** (shared by both menus): mouse sensitivity (slider), field of view (slider, 60–110°),
  invert Y (button toggling On/Off). The values apply at once.
- **HUD:** crosshair, timer, targets destroyed / total, a short "Checkpoint" message.

## Engine features shown

| Area | Used for |
|---|---|
| Scene, hierarchy, Outliner, Details, undo | building the tower; sections as groups |
| OBJ meshes and materials, relief (cone step) mapping | brick and metal walls, floor plates |
| Lights: directional sun with shadows, point lights (clustered), spot lights | sky light, lamps at checkpoints, target glow, explosion flash |
| Curves and surfaces: CurveSweep, PathFollower, CurveRenderer | spiral ramp and railings, targets on rails, a visible guide line in the tutorial part |
| Keyframe animation (Animator, clips) | moving platforms, gates, the beacon |
| Spin | rotating rings in the Crown section |
| Physics (Jolt): rigid bodies, colliders, triggers, raycasts, contacts, impulses, gravity | player capsule, crates, checkpoint triggers, shooting, explosions, ground check |
| Input map and Input panel | Move X/Z, Look X/Y, Jump, Sprint, Fire, Menu actions with default bindings |
| Pointer lock, mouse axes | first-person look |
| Game UI | menus, settings, HUD |
| GPU particles | explosions (bursts), sparks on the beacon, dust on landing |
| Game code: components, systems, queries (also parallel), hot reload | all game logic; parallel queries for target animation |
| Camera component | first-person camera, main-menu orbit camera |
| Export | the finished game as a standalone ZIP |

## Game code structure (`src/`)

Small, one responsibility per file; components are plain data, systems do the work.

- `components.h`: `Player` (speed, jump strength, sensitivity, yaw, pitch, grounded, checkpoint),
  `Target` (kind, points, the entity it opens, alive), `Checkpoint` (index, spawn position),
  `Explosive` (radius, impulse), `GameState` (one entity: phase Menu / Playing / Paused / Finished,
  timer, score, settings), menu tags (`MenuRoot`, `MenuButton` with an action id).
- `player.cpp`: look (mouse axes × sensitivity, pitch clamp), movement (velocity set on the body from
  the input actions, air control), ground check (raycast down), jump (impulse), upright body (angular
  velocity zeroed every frame), respawn below the checkpoint.
- `weapon.cpp`: fire action, cooldown, raycast from the camera, hit handling.
- `targets.cpp`: explosion (particle burst on a new emitter entity, flash light, radial impulse via a
  query over rigid bodies), key targets start their door's Animator.
- `checkpoints.cpp`: trigger contacts → checkpoint update and HUD message; the beacon finishes the run.
- `menu.cpp`: phase switching, button handling, sliders, showing and hiding menus, pointer lock.
- `hud.cpp`: timer, score, messages (UiText).
- `game.cpp`: registration of components, input actions and systems in order (Start, Update, LateUpdate).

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

Found by reading `verteron/sdk.h` and `abi.h` (ABI 7, SDK 0.7.0). Each one is either worked around in the
game or would need an engine/SDK change. Decision for the release plan: which of them belong before 1.0.0.

| # | Missing | Effect on this game | Workaround in the game |
|---|---|---|---|
| 1 | Visibility (and `MeshRenderer`, `Light`, `Spin`) is not in the SDK | menus cannot be hidden, destroyed targets cannot be hidden, lamps cannot flash | move UI off screen; destroy targets; flash with a particle burst instead of a light |
| 2 | no scene reload / restore from code | Restart and Main menu cannot reset the level (destroyed targets, moved crates) | the code stores the start poses and restores them; destroyed targets are hidden by moving instead of destroyed |
| 3 | no way to find a mesh or material by name, no prefab instantiation | targets, debris and decals cannot be spawned with a look; only invisible entities (particles, triggers) can be created | every target and crate is placed in the editor |
| 4 | no pause / time scale for the engine (physics, animation, particles, path followers) | the in-game menu cannot freeze the world | store and zero the velocities and gravity, stop Animators and PathFollowers; particles keep moving |
| 5 | no persistent storage (settings, best time) | settings reset on every start | none; documented |
| 6 | no audio | silent shots and explosions | none (out of scope for 1.0) |
| 7 | no rotation lock on rigid bodies, no character controller | the player capsule can tip over | zero the angular velocity and reset the rotation every frame |
| 8 | no overlap / sphere query | the explosion radius needs a query over all rigid bodies | iterate RigidBody + LocalTransform (fine at this size) |

Items 1–4 make the workarounds the largest part of the game code; they are the candidates for SDK 0.8.0
(1.0.0) if the plan is accepted.
