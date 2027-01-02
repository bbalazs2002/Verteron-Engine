# Verteron Engine

A game engine and editor that run in the browser. Build a scene, write the game code in **C++**, press Play, and
export a game that you can host on any web server. Rendering uses **WebGPU**.

![The Verteron editor](server/public/img/editor.webp)

> **Stable since v1.0.0.** The engine 1.0.0 and the SDK 1.0.0 are the first stable versions: project files, the game
> API and the SDK's module ABI stay compatible within 1.x (only a new major version breaks). A release is stable only
> when its release notes say so; others are marked experimental. Keep an exported copy of your projects.

## What it can do

- **Editor:** scene tree, component details, viewport tools, undo, Play mode, saves and autosave
- **Rendering:** GPU-driven culling, many lights with shadows, relief mapping, particles
- **Game features:** rigid body physics, keyframe animation, curves and surfaces, in-game UI, keyboard and mouse input
- **Game code:** C++20, compiled to WebAssembly and reloaded without losing the scene's state
- **Export:** a folder of static files that runs without the editor

Not there yet: audio, saved game data, skeletal animation, touch and gamepad input, a 2D mode.

## Use it

You need a browser with WebGPU; Chrome or Edge 113 or newer on a desktop computer is recommended.

| I want to… | Read |
|---|---|
| make my first project | [Getting started](docs/guide/getting-started.md) |
| learn the editor | [The editor](docs/guide/editor.md) |
| add physics, animation, UI or input | [Building a game](docs/guide/building-a-game.md) |
| write game code | [Game code](docs/guide/game-code.md) |
| publish my game | [Exporting and hosting](docs/guide/export-and-hosting.md) |
| build on my own computer | [The SDK](docs/guide/sdk.md) (experimental) |
| run my own server | [Running your own server](docs/guide/self-hosting.md) |

The app and the SDK are on [GitHub Releases](https://github.com/bbalazs2002/Verteron-Engine/releases): `v…` is the
app, `sdk-v…` is the SDK.

## Developing the engine

The rest of this page is for working on Verteron itself. Design (Hungarian):
[docs/Architecture.md](docs/Architecture.md). Progress: [docs/WORKLOG.md](docs/WORKLOG.md), for the website
[docs/WORKLOG-WEB.md](docs/WORKLOG-WEB.md). Visual design: [docs/design/VisualDesign.md](docs/design/VisualDesign.md).
The app service and the website: [server/README.md](server/README.md). To try the whole application on your own
computer before a release (Docker): [local/README.md](local/README.md).

## Requirements

| Tool | Version |
|---|---|
| CMake | ≥ 3.22 |
| Ninja | any recent |
| C++ compiler | C++20 (GCC ≥ 11, Clang ≥ 15, MSVC 2022) |
| Emscripten SDK | the version in [`toolchain/emsdk-version`](toolchain/emsdk-version) (web builds) |
| Browser | Chromium-based with WebGPU (Chrome/Edge 113+) |

Third-party libraries (GLM, tinyobjloader, GoogleTest) are fetched at configure time, pinned to exact versions.

## Building

### Native (GPU-less: engine core and tests)

```bash
cmake --preset native-debug
cmake --build build/native-debug
ctest --preset native-debug
```

With AddressSanitizer and UndefinedBehaviorSanitizer (also run in CI):

```bash
cmake --preset native-asan && cmake --build --preset native-asan && ctest --preset native-asan
```

The native WebGPU backend (Dawn) is optional: `-DVT_NATIVE_GPU=ON` with Dawn installed.

### Web (WebAssembly + WebGPU)

```bash
source /path/to/emsdk/emsdk_env.sh
cmake --preset web-debug          # or web-release
cmake --build build/web-debug
ctest --preset web-debug          # the core tests run under Node.js
python3 tools/serve.py build/web-debug/runtime --port 8080   # the demo game
python3 tools/serve.py build/web-debug/editor --port 8081    # the editor
```

Open <http://127.0.0.1:8080/> (runtime) or <http://127.0.0.1:8081/> (editor; `?selftest=1` runs a
scripted edit session and logs the result). The server must send cross-origin isolation headers
(`Cross-Origin-Opener-Policy: same-origin`, `Cross-Origin-Embedder-Policy: require-corp`);
`tools/serve.py` does this, `python3 -m http.server` does not.

## Repository layout

```
engine/       C++ engine
  core/         memory (arenas, pools, handles, tracking, fragmentation stats), jobs, reflection,
                command queue, JSON, GUIDs, logging
  ecs/          archetype ECS
  asset/        asset store (async, hot reload), asset database (GUIDs, .meta), importers (OBJ/MTL)
  serialization/ reflection-driven component serialization
  module/       user-module loader (relocatable WebAssembly modules, own heap, full unload)
  geometry/     mesh data and topology
  platform/     web (html5) and native (headless) platform layers, platform services
  scene/        scene components, hierarchy helpers, GPU scene synchronization
  render/, gpu/ renderer data and the WebGPU renderer (GPU culling, shadows, clustered lights, relief)
  shaders/      WGSL shader library
editor/       the editor: core (context, undo, theme, shell), panels, app (web: viewport, ImGui renderer)
runtime/      game launcher and the demo scene
web/          HTML shells
tests/        GoogleTest suites (native and WebAssembly)
tools/        development tools (dev server, headless web check, asset/font/icon generators)
cmake/        CMake modules
server/       the app service: website, accounts, projects, saves; the compiler service and the vt tool
sdk/          the SDK: headers, CMake package, templates
demos/        the Spire sample game
deploy/       deployment files for the Installer
local/        the local test environment (Docker Compose; never part of a release)
docs/         user guide (guide/), design documents and work logs
```

## Engineering principles

- **No leaks, ever.** Every allocation has an owner that frees it; allocations are tracked per subsystem
  (`MemoryTag`) and the tests check that memory returns to its baseline.
- **Fragmentation-aware.** WebAssembly memory cannot shrink, so the engine uses arenas, page-based pools
  that release empty pages, and dense ECS storage.
- **GPU-first.** The CPU runs control logic; mass computation belongs on the GPU.
- **SOLID and replaceable modules** behind small interfaces.

## License

[MIT](LICENSE)
