# Verteron SDK

> **Stable since 1.0.0.** SDK 1.0.0 is the first stable version (the same API and module ABI 8 as 0.8.1): game code
> keeps working within 1.x; only a new major version breaks. A release is stable only when its release notes say so.

Build Verteron game code on your own machine. The editor builds game code on the server; the SDK gives you
the same build locally, for offline work, your own IDE, or servers without the compiler service.

## Contents

| Path | What it is |
|---|---|
| `bin/vt`, `bin/vt.mjs` | The `vt` tool: the compiler service's build pipeline (same flags, source checks, import check) |
| `include/verteron/` | The SDK headers (`sdk.h` for game code, `abi.h` for the module ABI) |
| `cmake/` | CMake package: `find_package(VerteronSDK)` and `verteron_add_game_module()` |
| `templates/` | The starter game, the starter scene and the project `CMakeLists.txt` that `vt new` writes |
| `player/` | The Verteron player that `vt export` puts next to the game |
| `module-flags.json` | Compile and link flags of a game module (the single source for every build path) |
| `module-imports.txt` | The functions a module may import from the engine |
| `emsdk-version` | The Emscripten version the SDK is built and tested with |

## Requirements

- [Emscripten](https://emscripten.org/docs/getting_started/downloads.html), the version in `emsdk-version`
  (`emsdk install <version> && emsdk activate <version>`, then `source emsdk_env.sh`).
- Linux or macOS (on Windows use WSL, or the CMake route with `emcmake`).

## Quick start

```sh
source /path/to/emsdk/emsdk_env.sh
/path/to/verteron-sdk/bin/vt new mygame
/path/to/verteron-sdk/bin/vt build mygame      # -> mygame/build/game.wasm
/path/to/verteron-sdk/bin/vt export mygame     # -> mygame/build/export/
python3 mygame/build/export/serve.py           # play it at http://localhost:8000/
```

`vt build` compiles `src/**` (`.cpp`, `.cc`, `.cxx` units, headers `.h`, `.hpp`, `.hh`, `.inl`) into
`build/game.wasm`, reporting errors as `file:line:column: error: ...`. Compiled files are cached in
`build/cache/`, so a rebuild after a small change compiles one file.

`vt new` also writes `scenes/main.vtscene`: a camera, a light, a ground plate and a cube that the starter
code bobs. `vt export` packs the scenes, `assets/` and the built module into `game.pak` next to the player,
with `HOSTING.md` (the two headers a web server must send, and examples) and `serve.py`; it is the same
folder as the editor's *File > Export game*.

### Using it with the editor

Open the project folder in the editor with *File > Open local folder…*. The
editor mirrors the folder both ways: when `vt build` writes `build/game.wasm`, the editor loads the new
module and keeps the scene's state (hot reload). On a server with the compiler service the editor also
builds by itself when a source changes (*File > Build on save*); turn that off if you build locally.

### CMake and IDEs

The project `CMakeLists.txt` written by `vt new` uses the CMake package:

```sh
emcmake cmake -B build/cmake -DVerteronSDK_DIR=/path/to/verteron-sdk/cmake
cmake --build build/cmake                       # -> build/game.wasm
```

`build/cmake/compile_commands.json` gives clangd-based IDEs the flags and include paths. The CMake build uses
the same compile and link flags and checks the module's imports, but not the server's source rules (allowed
headers and language constructs): run `vt build` before you rely on a server build.

## What game code can use

Freestanding C++20 with the header-only part of the standard library (`<vector>`, `<array>`,
`<algorithm>`, `<optional>`, `<functional>`, `<cmath>`, ...), and the SDK (`verteron/sdk.h`): components,
systems, queries, entities, input, logging, math and fixed-size strings (`vt::String<N>`); the engine's
`vt::LocalTransform`, `vt::Name`, `vt::Parent` and `vt::Camera` (the active camera with the lowest entity
index is the game's view); curves (SDK 0.3.0, module ABI 4): the components `vt::CurveRenderer`,
`vt::CurveSweep` and `vt::PathFollower`, and the queries `vt::FindCurve(name)`, `vt::CurveLength`,
`vt::CurvePoint(curve, distance)`, `vt::CurveTangent` and `vt::CurveClosest(curve, point)` (evaluated by the
engine in double precision; curves are `.vtcurve` files under `assets/`, made in the editor). The starter
project's `Rider` follows `assets/curves/Path.vtcurve` with them. Physics (SDK 0.4.0, module ABI 5): the
components `vt::RigidBody` and `vt::Collider` (box, sphere, capsule, trigger) and `vt::Raycast`,
`vt::AddForce`, `vt::AddTorque`, `vt::AddImpulse`, `vt::SetVelocity`, `vt::SetAngularVelocity`,
`vt::Velocity`, `vt::AngularVelocity`, `vt::Gravity` / `vt::SetGravity` and `vt::ForEachContact(fn)` (the
contacts that began or ended during the last physics update); the engine steps the simulation after the
game's systems. Animation (SDK 0.5.0, module ABI 6): the component `vt::Animator` (clip, wrap, time, speed,
playing) and `vt::FindAnimation(name)` / `vt::AnimationDuration(clip)`; clips are `.vtanim` files under
`assets/`, made in the editor's Animation panel; the engine applies them after the game's systems. Game UI
(SDK 0.6.0, module ABI 6): the components `vt::UiRect`, `vt::UiPanel`, `vt::UiText`, `vt::UiButton` (read
`clicked`) and `vt::UiSlider` (read `value`, `changed`); the engine runs the buttons and sliders before the
game's systems and draws the UI over the scene. Input (SDK 0.6.0, module ABI 7): the project's input map (`settings/input.vtinput`, edited in the editor's
Input panel: name, button or axis, description, keys and mouse) describes every action; game code asks for them
by name in the module body (`vt::Action g_jump = game.Action("Jump")`) and reads them in systems (`Pressed()`,
`Down()`, `Value()`). Keys and the mouse can also be read directly
(`vt::KeyPressed`, `vt::MouseDelta`, `vt::MousePressed`, ...); `vt::LockPointer(true)` hides the pointer for
first-person cameras. Particles (SDK 0.7.0): `vt::ParticleEmitter` (rate, burst, lifetime, speed, cone,
acceleration, sizes, colours, additive or alpha blending); the GPU simulates and draws them. Game flow and
assets (SDK 0.8.0, module ABI 8): `ctx.Clone(e)` copies an entity with its components and children (prefabs
kept hidden in the scene); `vt::FindMesh` / `vt::FindMaterial` give ids for `vt::MeshRenderer`;
`vt::ResetScene()` puts the scene back as the game started and runs the Start systems again;
`vt::SetTimeScale(0)` pauses the world (physics, animation, particles, `DeltaTime`) while the UI keeps
working (`ctx.UnscaledDeltaTime()`); `vt::Visibility`, `vt::MeshRenderer`, `vt::Light` and `vt::Spin` are
available too. SDK 0.8.1 (same module ABI): `vt::RigidBody::lockRotation` keeps a dynamic body upright
(characters: no code has to reset its rotation), and `vt::LightType::Ambient` lights a scene evenly. Library parts
that need compiled code (`std::string`, `std::to_string`, `std::unordered_map`, iostreams, threads, files)
are not available; the build names the function and suggests a replacement. `ctx.ParallelEach<A, B>(fn)`
spreads a query over the engine's worker threads: `fn` may only change the components it is given and may
log, read keys and query curves (not physics); anything else stops the system with an error. See the engine's architecture
document, chapter 11, for the details.

## Commands

```
vt new <dir>            create a game project (src/game.cpp, scenes/main.vtscene, CMakeLists.txt, .gitignore)
vt build [dir]          compile <dir>/src/** into <dir>/build/game.wasm
vt export [dir]         the playable game in <dir>/build/export (player, game.pak, HOSTING.md, serve.py)
  --out <dir>           another output folder (only an earlier export is replaced)
  --name <name>         the game's name (page title; default: the project folder's name)
vt check <module.wasm>  check a module's imports against the engine's allowlist
vt version              show the SDK, module ABI and Emscripten versions
  --emsdk <dir>         the Emscripten SDK (default: $EMSDK)
  --sdk <dir>           the Verteron SDK (default: the directory the tool is in)
```

`vt version` shows the module ABI the SDK targets. The ABI only grows (new host functions are appended), so
modules built with an older SDK keep working in newer engines; a module built with a newer SDK than the
engine supports refuses to register, and the editor reports it.
