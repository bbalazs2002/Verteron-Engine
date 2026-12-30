# Verteron Engine

A web-based 2D/3D game engine and editor. Games are written in **C++** (compiled to WebAssembly) with
custom **WGSL** shaders, and rendered with **WebGPU**. The editor runs in the browser; the server only
stores projects and compiles user code.

> Status: early development. M0 (build skeleton), M1 (engine core, user-module loader prototype), M2 (GPU
> scene and renderer) and M3 (the editor: panels, viewport, gizmos, undo/redo, Play mode) are done; M4
> (server and persistence) is next.
> Design (Hungarian): [docs/Architecture.md](docs/Architecture.md). Progress: [docs/WORKLOG.md](docs/WORKLOG.md).
> Visual design: [docs/design/VisualDesign.md](docs/design/VisualDesign.md).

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

The native WebGPU backend (Dawn) is optional: `-DWG_NATIVE_GPU=ON` with Dawn installed.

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
docs/         design documents and work log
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
