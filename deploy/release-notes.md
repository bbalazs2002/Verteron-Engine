Install or update with the [Installer](https://github.com/bbalazs2002/Installer) (1.3.0 or newer with its `auth`
module 1.3.0 since Verteron 0.9.0): the release carries `deploy.json`, `docker-compose.deploy.yml`, `image.tar.gz`,
`image-compiler.tar.gz`, `auth-theme.tar.gz`, `migrations.txt` and `SHA256SUMS`.

## New in 1.0.0: the first stable release

Verteron 1.0.0 is the first stable release. The basic feature set is considered stable: the editor, 2D/3D rendering
with WebGPU, game code in C++ compiled on the server, physics, keyframe animation, game UI, GPU particles, input,
export of playable games and central sign-in. The project and scene formats and the game API stay compatible within
1.x (the engine follows SemVer: only a new major version breaks). The SDK is 1.0.0 (stable), with the same API and
module ABI 8 as 0.8.1; games built with SDK 0.8.x keep working.

Changes since 0.9.0:

- The sign-in pages show the finished logo at once (no intro animation).
- The user guide was checked against the current version.
- The release-notes intro names Installer 1.3.0 with its `auth` module 1.3.0, and `auth-theme.tar.gz` among the
  release files.

Updating from 0.9.0:

- No new settings or migrations; the same Installer requirement as 0.9.0 (Installer 1.3.0 with its `auth` module
  1.3.0).
- A project on engine 0.9.x moves to 1.0.0 with *Change engine version* on the *Projects* page. 1.0.0 is a new major
  version, so the move asks to confirm and first keeps the project's latest save as its system save (replacing an
  older system save), so you can go back to it.
- Stored game code built by an older engine is rebuilt when the project is opened.

## New in 0.9.0: Central sign-in

A minor release, because updating needs new input; the SDK (0.8.1, module ABI 8) is unchanged.

Central sign-in:

- **Needs Installer 1.3.0 and its `auth` module 1.3.0** (`deploy.json` schema 3). The update asks for the site's
  public address (`--auth-public-url https://<subdomain>`).
- People sign in with the central account (password and authenticator app), by invitation only:
  `installer auth invite add verteron --email ADDRESS`. **Nobody can sign in until they are invited, the maintainer
  too.**
- Everybody signs in again. Projects of earlier accounts are taken over on the *Account* page.
- *Sign out* signs out of every application on the device. `VERTERON_REGISTRATION` is gone.
- When a session ends while the editor is open, signing in on another tab lets the next save through.
- New migration `0002_central_auth.sql`; a new release file, `auth-theme.tar.gz`.

Editor:

- Outliner: dragging onto a group or entity and the right-click menu now work on the whole row (before, only on the
  eye button at the row's end).
- Entity clipboard: *Cut* / *Copy* / *Paste* (Ctrl+X/C/V, in the *Edit* menu and the Outliner menu, which also has
  *Paste as child*). A paste is one undo step, and pasted entities keep their world position.
- Loading screen: the animated SVG logo again (sharp and shown at once, no broken-image placeholder); it may pause
  briefly while the editor starts.

Website:

- The animated logo's grid bends on the same clock as the rest of the animation (it was drawn bent in the first
  frames).

## New in 0.8.9: Game code built by an older engine is rebuilt

A small release; the SDK (0.8.1, module ABI 8) is unchanged.

- Every server build writes `build/game.engine` next to `build/game.wasm`. When a project is opened, a stored
  module whose stamp is missing or names another engine is rebuilt before it runs (the old one runs only if the
  build yields no module). This fixed the GPU hang (`DXGI_ERROR_DEVICE_HUNG`) in Spire seen in an older project,
  which kept running a module compiled for an earlier engine. The first open of an older project after the
  update starts one build.
- The compiler's object cache key includes the engine release, and *File > Force rebuild* (Ctrl+Shift+B)
  compiles every file without the cache. The File menu's build group: *Build game code*, *Force rebuild*,
  *Build on save*.
- Typing in the code editor works again (Chrome's EditContext input: characters were blocked while Backspace
  and Ctrl+Z worked).

- No new settings, volumes or migrations: updating from 0.8.8 needs no input (Installer 0.6.1 or newer).

## New in 0.8.8: Particles without a new GPU buffer per shot

A small release; the SDK (0.8.1, module ABI 8) is unchanged.

- The Spire GPU test variants (v0.8.7) tied the GPU hangs (`DXGI_ERROR_DEVICE_HUNG`) to particle emitters that
  come and go: every muzzle flash or explosion made the renderer create a new particle buffer and reset all
  particles, several times a second while shooting.
- Now the particles live in one pool with stable per-emitter slices: only drawn emitters take room, freed ranges
  are reused, the pool is repacked before it grows, shrinks when mostly empty and is released when unused. The
  beacon sparks no longer restart at every shot.

- No new settings, volumes or migrations: updating from 0.8.7 needs no input (Installer 0.6.1 or newer).

## New in 0.8.7: Spire GPU test variants

A small release; the engine and the SDK (0.8.1, module ABI 8) are unchanged.

- File > Load demo > Spire GPU tests loads Spire without one feature, to find what hangs the GPU on shots:
  **No particles** (no particle emitter), **No game lights** (the game creates no light), **No relief** (no
  cone step ray march), **No shot effects** (a shot spawns nothing) and **Minimal** (all of them and no
  shadows). The HUD's bottom left corner names the variant.

- No new settings, volumes or migrations: updating from 0.8.6 needs no input (Installer 0.6.1 or newer).

## New in 0.8.6: Clicks that do not stick, input independent of the frame

A small release; the engine and the SDK (0.8.1, module ABI 8) are unchanged.

- Fix: a game UI button that hides its own page when clicked (such as Spire's Play) reported the click in every
  later frame. In Spire this restarted the run every frame: shots stalled, and the pause menu closed at once.
  Every button and slider now starts each frame cleared.
- The game's mouse in the editor comes straight from the input events, no longer from the editor's UI frame:
  the release of a press always reaches the game, and a click whose press and release fall between two frames
  still counts, whatever the frame rate (the exported player too).
- Spire's log lines show their values.
- Website: signed-in users see the landing page too.

- No new settings, volumes or migrations: updating from 0.8.5 needs no input (Installer 0.6.1 or newer).

## New in 0.8.5: Spire menu on P, GPU diagnostics

A small release; the engine and the SDK (0.8.1, module ABI 8) are unchanged.

- Spire: the in-game menu is on **P** (P closes it again); the HUD always shows the key in its lower right
  corner. While the game holds the mouse pointer the browser keeps Escape for itself (it only releases the
  pointer, which still pauses the game), so no game menu can rely on it; the user guide says so.
- Lost GPU device: the message also says how many frames before the loss the drawn meshes, lights and
  particle emitters last changed. For diagnosis, `?gpu=noparticles`, `nolights` (point and spot lights),
  `noshadows` or `noocclusion` in the editor's URL turns that part of the rendering off.
- Spire logs its button clicks (Output Log), to explain a menu that closes by itself.

- No new settings, volumes or migrations: updating from 0.8.4 needs no input (Installer 0.6.1 or newer).

## New in 0.8.4: Projects open again

A small release; the engine and the SDK (0.8.1, module ABI 8) are unchanged.

- Fix: in 0.8.3 projects did not open ("Transition was aborted because of invalid state. ViewTransition opt-in
  disabled"). The website animates its page changes (view transitions); arriving in the editor the browser
  aborted that animation, and the editor took the aborted animation for a fatal error. The editor page now
  opts out of it, skips it when the browser starts one anyway, and ignores such aborts.

Website:

- The landing page opens with the animated logo; *Stop animations* and reduced motion show the still one.
- Top menu: slashes between the entries, the current page highlighted.
- Download page: three SDK versions (the latest stable and the two before it; the three newest while none is
  stable) and a link to all releases.

- No new settings, volumes or migrations: updating from 0.8.3 needs no input (Installer 0.6.1 or newer).

## New in 0.8.3: New website, editor fixes from the 0.8.2 check

The engine and the SDK (0.8.1, module ABI 8) are unchanged.

Website:

- New look: half hull, half wireframe 3D bodies, a star field, lightning dividers and cut panels, arrival
  animations; on phones the 3D bodies stand below the text.
- The landing page is made of short blocks that lead to new pages: *Features*, *Docs* (the user guide:
  getting started, the editor, game code, building a game, the SDK, export and hosting, self-hosting) and
  *Download* (SDK, GitHub). The README is rewritten for users.
- The engine, the editor and the SDK are marked experimental wherever the site shows a version; the labels
  come from the list of stable releases (`deploy/stable-releases.txt`). The landing page no longer promises
  2D games (2D mode is planned for M10).
- Font and other URLs follow `BASE_PATH`; a test follows every link of the public pages.

Editor and engine:

- Editor Play: Shift+Esc alone gives the mouse and keyboard back to the editor (also when the browser
  releases the pointer lock while Shift is held). Ctrl+Shift+Esc and Shift+F1 are removed. While the game
  has the input without the pointer lock, a hint in the viewport corner says so.
- *File > Import project*: a blocking window is shown while the import runs.
- Output Log: long lines wrap; lines can be selected (click, Shift+click, Ctrl+click, Ctrl+A) and copied
  (Ctrl+C or the context menu); *Copy all* copies the whole log.
- Lost GPU device: the error page and the console name the editor mode, the scene size and how long before
  the loss the pointer lock was requested. `?rawpointer=0` in the editor URL asks for the plain pointer lock
  (no raw mouse movement), for comparison.
- Loading screen: the logo intro is re-rendered (the grid above the V stays flat until the particle lands)
  and is shown only once it has fully downloaded (it could restart before the V was drawn).
- Spire sample: Escape only pauses (P or *Resume* continues); pauses, pointer requests and hits are logged;
  weaker ambient light; the handrail ends at the last stone; the crates checkpoint says to shoot the blue
  target for the lift.
- Releases are marked experimental unless released as stable (the first stable release will be v1.0.0).
- No new settings, volumes or migrations: updating from 0.8.2 needs no input (Installer 0.6.1 or newer).

## New in 0.8.2: Smooth editor loading animation

A small release; the engine and the SDK (0.8.1, module ABI 8) are unchanged.

- Editor loading screen: the animated logo is now an animated WebP, an intro played once (7.2 s)
  followed by a seamless 6.4 s loop, instead of the animated SVG. The SVG stood still while the engine's
  start-up blocked the browser's main thread (`?trace=loader` showed one 480 ms task); animated images
  keep playing during the start-up. 1.5x size, 25 fps, quality 55 with alpha (658 KB intro, 760 KB loop;
  the loop file only loads if the start-up takes longer than the intro). The engine starts at once again,
  without waiting for the intro. Reduced motion shows the still logo.
- The logo SVGs' idle loop animations share one 6.4 s period.
- A new *Loader logo* GitHub workflow (`tools/logo/render_loader_webp.mjs`) renders the WebP files from
  the SVG.
- Editor Play keys are unchanged in this release (Ctrl+Shift+Esc or Shift+F1); Shift+Esc comes later.
- No new settings, volumes or migrations: updating from 0.8.1 needs no input (Installer 0.6.1 or newer).

## New in 0.8.1: Import project in the editor, display font and diagnostics

A small release; the engine and the SDK (0.8.1, module ABI 8) are unchanged.

- Editor: *File > Import project (.zip)* replaces the open project's files with an exported
  `-project.zip` (a `-game.zip` is refused). It warns first and saves the current state as a manual save
  named "Before import", which *Saves...* brings back; nothing is replaced if that save fails.
- Site pages: the VERTERON wordmark now really uses Verteron Display (the font file the stylesheet asked
  for was never shipped; the client build now copies it, and a test checks every `url()` of `site.css`).
- Editor page: `?trace=loader` in the URL logs the start-up timeline, main-thread long tasks and frame
  gaps to the browser console, to find stutters of the loading animation.
- A lost GPU device now shows the browser's reason and advice: restart the browser when no GPU adapter is
  left, and look at the Log Messages on `chrome://gpu`.
- Editor Play keys are unchanged in this release (Ctrl+Shift+Esc or Shift+F1); Shift+Esc comes later.
- No new settings, volumes or migrations: updating from 0.8.0 needs no input (Installer 0.6.1 or newer).

## New in 0.8.0: Spire improvements, rotation lock and ambient light (SDK 0.8.1)

- Game code: the [SDK 0.8.1](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.8.1)
  (same module ABI 8, modules built with older SDKs keep working) adds `vt::RigidBody::lockRotation`
  (a dynamic body only translates, for upright characters) and `vt::LightType::Ambient` (scene ambient
  light; *Create > Ambient light*).
- Editor Play input: the game gets the mouse and keyboard only after a click in the viewport;
  Ctrl+Shift+Esc or Shift+F1 gives them back to the editor. **These keys will change to Shift+Esc in the
  next release.** Pointer lock uses unadjusted (raw) mouse movement where the browser supports it.
- Spire sample game: a solid pillar, the player's rotation lock, an ambient light in the tower, stronger
  gravity for the player, muzzle flash and tracer, grouped menus and HUD, Escape opens the menu.
- Projects page: *Import project* creates a project from an exported `-project.zip` (a `-game.zip` is
  refused). Export zips end in `-project` / `-game`.
- Editor: *File > Upload files* (was *Import files*); the Uploads panel names the destination folder; the
  loading animation is preloaded.
- Server: a lost database connection no longer ends the process; requests fail meanwhile, `/healthz`
  reports the database as not ready, and the pool reconnects by itself.
- Docs: M10 material editor and configurable skybox.
- No new settings, volumes or migrations: updating from 0.7.1 needs no input (Installer 0.6.1 or newer).

## New in 0.7.1: data in the installation folder (Installer 0.6)

A fix release for the Installer's new volume rules; the engine, the editor and the SDK (0.8.0) are
unchanged.

- **Needs Installer 0.6.1 or newer.** Installer 0.6 refuses releases with named Docker volumes, so 0.7.1
  keeps its data in bind mounts below the installation folder: `shared/data/blobs` (project files and
  saves) and `shared/data/compile_cache` (the compiler's object cache, not backed up). Either may be a link
  or a mount point to another disk, created before the installation.
- Both services run as the installer's user (`user: "${APP_UID}:${APP_GID}"`) so that they can write
  there.
- **Updating from 0.7.0 or older:** the Installer stops the application, copies the data of the old
  `blobs` and `compile_cache` volumes into these folders once, and starts 0.7.1. The compose review marks
  the changed `volumes` lines as risky, so run the update interactively and confirm them (an unattended
  update stops there). The old volumes are kept: remove them with the command the Installer prints once
  the projects open.
- No new settings or migrations.

## New in 0.7.0: game flow and prefabs for game code (SDK 0.8.0)

This is the release candidate for 1.0.0, and 1.0.0 may ship with the same content.

- Game code: the [SDK 0.8.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.8.0)
  (module ABI 8) adds `SystemContext::Clone` (copies an entity with its subtree, for prefabs),
  `vt::FindMesh` / `vt::FindMaterial` (look up catalog assets by name for `vt::MeshRenderer`),
  `vt::ResetScene()` (restarts the scene from the snapshot taken when Play or the game started),
  `vt::SetTimeScale` / `vt::TimeScale` (scales world systems, physics, particles and `DeltaTime`;
  `UnscaledDeltaTime()` keeps menus running while paused), and the engine components `vt::Visibility`,
  `vt::MeshRenderer`, `vt::Light` and `vt::Spin`. Modules built with older SDKs keep working.
- Editor: *File > Load demo > Demo / Spire* loads a sample scene (Spire, a first-person sample game, is
  disabled until it ships); *Duplicate* uses the same subtree copy as `Clone`.
- Docs: the Spire sample game plan, 2D mode and more game code services in M10, new development
  opportunities (SDF implicit shapes, spatial partitioning, bounding geometry, resolving name lookups at
  export), and the manual verification plan for 1.0.0.
- No new settings, volumes or migrations: updating from 0.6.0 needs no input.

## New in 0.6.0: GPU particles; release candidate for 1.0 (M8 complete)

This is the release candidate for 1.0.0: M8 (physics, animation, game UI, keyboard and mouse input and
particles) is complete, and 1.0.0 may ship with the same content.

- Simple GPU particles: new `ParticleEmitter` component: emission rate, burst, lifetime and speed ranges,
  emission cone around +Y, shape radius, acceleration, drag, start/end size and colour, additive or alpha
  blending. The particles are simulated on the GPU in a compute pass and drawn as soft, camera-facing quads
  into the HDR image, depth-tested against the scene.
- Editor: *Create > Particle emitter* (also in the Outliner's menu); Edit mode previews the selected
  emitters, Play runs all of them and Pause holds them. The demo scene's sun gets flares.
- Game code: the [SDK 0.7.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.7.0)
  adds `vt::ParticleEmitter`; the module ABI stays 7, so modules built with older SDKs keep working.
- No new settings, volumes or migrations: updating from 0.5.0 needs no input.

## New in 0.5.0: game UI and input (M8, part 3)

- Game UI basics: new components `UiRect`, `UiPanel`, `UiText`, `UiButton` and `UiSlider`, laid out in
  1080-tall UI pixels; buttons and sliders take the pointer before the game code runs; text uses an SDF font
  baked from Inter. The UI layer renders first: opaque UI rectangles write the depth before the 3D passes, so
  the scene hidden behind them is skipped. Editor: *Create > UI*, *View > Game UI*; the viewport pointer
  drives the UI in Play mode.
- Keyboard and mouse input: the project's input map (`settings/input.vtinput`, exported with the game)
  describes every action (name, button or axis, description, key and mouse bindings, axis scale). New
  projects and `vt new` get a starter map. Game code asks for actions by name (`game.Action("Jump")`,
  `Pressed()`, `Down()`, `Value()`), can read keys and the mouse directly (`vt::KeyPressed`,
  `vt::MouseDelta`, `vt::MousePressed`, ...) and lock the pointer for first-person cameras
  (`vt::LockPointer`). The player feeds its events into the same input state.
- Editor: new *Input* panel: every action is edited the same way (rename, kind, description, key capture,
  mouse inputs, axis scale), shows how many places in `src/` use its name, can be removed (with a warning
  when the code still uses it), and names the code asks for but the map lacks are listed with *Define*;
  undoable and live in Play.
- Scene physics settings: gravity (direction and strength) and global forces (acceleration or force mode)
  are saved in the scene; edited in the new *Physics* panel, undoable, live in Play and restored on Stop;
  exported games apply them too. Older scenes get the default gravity.
- Editor fixes: Ctrl/Cmd+C/V/X in text fields; Outliner groups (*Create > Group*, Ctrl+G; dragging a
  selected entity moves the whole selection); the entity's type in the Details header; a *Camera Preview*
  panel (selected or active camera) and *Create > Camera*; nothing can be selected in Play or Pause, and
  Play clears the selection; every editor window opens from the *Window* menu (sorted by title), and only
  there.
- Game code: the [SDK 0.6.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.6.0)
  (module ABI 7) adds the UI components (`vt::UiRect`, `vt::UiPanel`, `vt::UiText`, `vt::UiButton`,
  `vt::UiSlider`), `vt::Action`, the direct key and mouse queries, `vt::Key` and `vt::LockPointer`;
  modules built with older SDKs keep working.
- No new settings, volumes or migrations: updating from 0.4.0 needs no input.

## New in 0.4.0: keyframe animation (M8, part 2)

- Animation clips: `.vtanim` files under `assets/`. A clip animates any numeric component field
  (position, rotation, scale, light intensity, colours, game components) of an entity and of its named
  children (paths like `Arm/Hand`); step, linear or smooth interpolation; rotations take the short way;
  booleans and integers step.
- New `Animator` component: clip, wrap (Once, Loop, Ping pong), time, speed, playing. It runs in Play
  mode and in exported games after the game code and before physics, so kinematic bodies follow
  animations; a stopped Animator holds its pose.
- Editor: new *Animation* panel: *Animate* (adds an Animator with a new clip), duration, preview time
  (dragging it sets the animated values in the scene), *Key transform* / *Key field* from the current
  values, tracks with interpolation and a small key timeline, delete key / track; undoable; clips are
  saved with the project.
- Game code: the [SDK 0.5.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.5.0)
  (module ABI 6) adds `vt::Animator`, `vt::FindAnimation(name)` and `vt::AnimationDuration(clip)`;
  modules built with older SDKs keep working.
- No new settings, volumes or migrations: updating from 0.3.0 needs no input.

## New in 0.3.0: physics (M8, part 1)

- [Jolt Physics](https://github.com/jrouwe/JoltPhysics) (v5.7.0) rigid bodies: new components
  `RigidBody` (static, kinematic or dynamic; mass, friction, restitution, damping, gravity scale,
  continuous collision, sleeping) and `Collider` (box, sphere or capsule, offset, trigger). Physics
  runs in fixed 60 Hz steps in Play mode and in exported games; moved bodies write back to the scene,
  also under parents; moving a node from outside teleports its body; kinematic bodies push dynamic ones.
- Editor: *Create > Physics* (Ground, Box, Ball); collider outlines in the viewport (*View > Icons*).
- Game code: the [SDK 0.4.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.4.0)
  (module ABI 5) adds `vt::Raycast` (skips triggers), `vt::AddForce`, `vt::AddTorque`,
  `vt::AddImpulse`, `vt::SetVelocity`, `vt::SetAngularVelocity`, `vt::Velocity`,
  `vt::AngularVelocity`, `vt::Gravity`, `vt::SetGravity`, `vt::ForEachContact` (begin and end
  contacts) and the `vt::RigidBody` / `vt::Collider` components; modules built with older SDKs keep
  working.
- Fixes: the Parameters and Knots lists showed raw `{:.4f}` text; *Create > Circle* makes a closed curve.
- No new settings, volumes or migrations: updating from 0.2.2 needs no input.

## New in 0.2.2: parametrization, engine version dialog, movable code editor

- Curve and surface parametrization: parameter spacing (uniform, chord length, centripetal with an
  exponent, Foley–Nielson, arc length or manual intervals) for curves and for each surface direction,
  and an optional parameter domain, set in the Details panel. Files gain the optional fields
  `exponent`, `intervals` and `domain`; older files still load.
- Projects page: *Change engine version* in each project's menu opens a dialog listing the engine
  versions the server hosts. Compatible upgrades happen at once; a breaking upgrade asks first and
  keeps the latest save as the system save; moving to an older engine is refused with an explanation
  (API: `PUT /api/projects/:id/engine`).
- The built-in code editor window moves by its title bar, resizes from every edge and corner and has a
  full screen button (or double-click the title bar); its buttons are icons with tooltips.
- The SDK stays [0.3.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.3.0).
- No new settings, volumes or migrations: updating from 0.2.1 needs no input.

## New in 0.2.1: editor review fixes

- Demo mode shows the project features, disabled and with an explanation: the File menu's project
  items, a sample project in *Content Browser > Files*, a read-only *Code Editor* preview and an
  *Uploads* panel.
- Fixes from the review: no selection in Play mode; a file manager in *Content Browser > Files* (folder
  tree, new folder, rename, cut / copy / paste, duplicate, delete, drag to move, *All files*); a loading
  screen while the code editor (Monaco) loads; pan and dolly follow the camera speed; files that are not
  text open as a description; *View > Icons* (was *Light icons*).
- Full screen (top bar button, *View > Full screen*, Shift+F11) and maximize a panel over the work area
  (Shift+Space, *Window > Maximize* or the button on each panel's tab).
- Hiding: the Outliner's eye hides an entity in the editor only; *Details > Hidden in game* hides it in
  Play mode and exported games (new `Visibility` component).
- Icons instead of button labels (a Tabler Icons subset), each with a tooltip; the wordmark uses
  Verteron Display, the logo's titling face.
- Website: a `/browser-check` page that checks what the editor needs (WebGPU and the rest).
- The SDK stays [0.3.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.3.0).
- No new settings, volumes or migrations: updating from 0.2.0 needs no input.

## New in 0.2.0: curves and surfaces (M7)

- Curve and surface assets (`.vtcurve`, `.vtsurface` under `assets/`): Bezier, B-spline and NURBS
  curves and surfaces, evaluated on the GPU and drawn by the existing mesh path; curves as lines of
  constant pixel width, also in the game (`CurveRenderer.visibleInGame`).
- Editor: *Create > Curve / Surface*, control points in the viewport (click, Shift+click, Move gizmo),
  operations in the Details panel (degree, split, knot insertion, interpolation), all undoable.
- `CurveSweep` (a profile swept along a curve without twisting) and `PathFollower` (constant-speed
  movement along a curve).
- Game code: module ABI 4 curve queries in the SDK 0.3.0 (`vt::CurvePoint`, `vt::CurveTangent`,
  `vt::CurveLength`, `vt::CurveClosest`, `vt::FindCurve`); modules built with older SDKs keep working.
  The [SDK 0.3.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.3.0) also makes `vt new`
  start with a path curve and a `Rider` that follows it.
- No new settings, volumes or migrations: updating from 0.1.0 needs no input.

## New in 0.1.0: export (M6)

- *File > Export game (.zip)* in the editor: a folder with the Verteron player, `game.pak` (scenes,
  assets, the built game module), `HOSTING.md` (the two headers a web server must send, with nginx,
  Apache, Caddy, Netlify and Cloudflare Pages examples) and `serve.py` for trying it locally. It runs on any static host.
- Scenes get a `Camera` component; the active camera is the game's view. In Play mode the editor's
  viewport looks through it (*Game camera*), and cameras show as pickable icons.
- The [SDK 0.2.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.2.0) adds
  `vt export` (the same folder from the command line), a starter scene in `vt new` and `vt::Camera`
  for game code.
- No new settings, volumes or migrations: updating from 0.0.3 needs no input.

## New in 0.0.3

- Game modules run on every worker thread: `ParallelEach` queries (module ABI 3) spread a system's
  chunks over the job system. Modules built with the [SDK 0.1.0](https://github.com/bbalazs2002/Verteron-Engine/releases/tag/sdk-v0.1.0)
  (`vt build`, local builds) need this version.
- Game code compiles in the background: the editor stays responsive and swaps the module in when it
  is ready.
- Much smaller images: the compiler image keeps only the toolchain files a game module build uses
  (download about 200 MB instead of 865 MB); the app image drops npm and development-only files.
- No new settings, volumes or migrations: updating from 0.0.2 needs no input.

## New in 0.0.2: game code (M5)

- Projects get a C++ game module (`src/**`): a starter `src/game.cpp` is written into new projects.
  *Build game code* (Ctrl+B) or *Build on save* compiles it on the server and the editor hot-reloads
  it; compile errors appear in the Output Log.
- A second service, **compiler** (image `verteron-compiler`), runs the Emscripten toolchain in a
  read-only, network-isolated container (limits: 1.5 GiB RAM, 1.5 CPU). It is optional: stop it with
  `installer service verteron compiler stop`; the editor then reports that builds are unavailable.
- New setting `COMPILER_SECRET` (generated at install, at least 32 characters) shared by the app and
  the compiler. Update from 0.0.1 interactively (menu): the Installer offers to generate it; an
  unattended update stops until it is set.
- New volume `compile_cache` (compiled-unit cache, excluded from backups).

See [docs/WORKLOG.md](https://github.com/bbalazs2002/Verteron-Engine/blob/main/docs/WORKLOG.md) for
what this version contains.
