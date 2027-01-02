# Verteron Engine — Work Log

What is implemented, what is open, and what was learned, so that work can resume in a new session. The
design (Hungarian) is [Architecture.md](Architecture.md); its section numbers are cited as "Architecture N".

## How to resume

1. Read this file, then the Architecture sections of the area you work on.
2. Dev server (see `/root/MAINTENANCE-LOG.md`): 2 cores, 3.5 GB RAM, no GPU, shared with other services.
   cmake 3.22, ninja, gcc 11.4, Emscripten 7.0.5 in `/opt/emsdk` (`toolchain/emsdk-version`), Node.js from
   `/opt/emsdk/node/*/bin`, headless Chrome in `/opt/chrome-headless-shell`. Native builds are GPU-less
   (`VT_NATIVE_GPU=OFF`).
3. Build and test (one build tree at a time, `-j1`, check `free -h` first):
   ```bash
   cmake --preset native-debug && cmake --build build/native-debug -j1
   build/native-debug/tests/tests_core && build/native-debug/tests/tests_editor
   cd server && npx tsc -p tsconfig.json --noEmit && npx tsc -p client/tsconfig.json --noEmit
   ```
   After adding a test file, re-run the configure step. Web builds, ASan and every browser check run in CI;
   screenshots: `gh run download <id> -n verteron-editor-web` (or `-n runtime`).
4. Git: https://github.com/bbalazs2002/Verteron-Engine, branch `main`, pushed with `gh` (fine-grained token).
   Identity `bbalazs2002` + GitHub noreply address. CI: `gh run list`, `gh run watch <id>`.
5. CI starts **by hand only** (user, 2027-01-01): no push and no pull request starts it. Start the parts that the
   change needs: `gh workflow run ci.yml --ref <branch> -f server=true -f website=true`.

   | Part | When |
   |---|---|
   | `native` | engine, editor logic |
   | `sanitizers` | memory handling, threads |
   | `server` | server, website, user guide, README links |
   | `website` | the website's look (artifact `verteron-site`) |
   | `web` | shaders, runtime, editor UI, bridge, SDK, export, `server/Dockerfile` |
   | `compiler` | `server/Dockerfile.compiler`, compiler service |
   | `all` | before a release: on the commit that gets the tag |

   Documentation alone needs none. `release.yml` does not run the native, sanitizer, server and browser checks
   itself, so a release without an `all` run is unchecked.

## Conventions (from the user)

- Plans may be Hungarian; documentation, code comments, UI text, file and folder names are English.
- SOLID + design patterns; replaceable modules behind stable interfaces.
- No memory leaks, ever: every allocation has an owner that frees it. WASM memory cannot shrink, so also
  avoid fragmentation (pools, arenas, dense rows).
- GPU-first: only control runs on the CPU (exception: Jolt rigid bodies).
- Lazy redraw in the editor only; games render every frame.
- Mermaid diagrams only. Verteron Display only for titles and the wordmark, never running text.
- Resources: the server froze once from memory exhaustion. Batch changes into few build and verify cycles;
  never a build and a browser together; local Chrome only to debug visuals.
- Releases: after the user's go-ahead, a background agent does the version bump, CI, tag and release.
- Every release is experimental unless the user asks for that release to be stable, after v1.0.0 too (user,
  2027-01-01): the workflows add "(experimental)" to the title and `deploy/experimental-notice.md` to the
  notes unless the tag is listed in `deploy/stable-releases.txt` (not GitHub's pre-release flag: the Installer
  would no longer offer the release). All existing releases were marked the same way by hand.
- The production domain never appears in the public repo (`<subdomain>`).

## Status

| Milestone | Status |
|---|---|
| M0–M8 (skeleton, core, GPU renderer, editor, server, game code, export, curves and surfaces, game features) | done; v1.0.0 stable, SDK 1.0.0 (module ABI 8) |
| M9 | not started (Architecture 20) |
| M10 — collection point (to be split later) | not started, discuss first (see below) |

What exists is described in Architecture.md (by area) and in the release table below.

### Open items

- [ ] **Next round (user, 2027-01-02):** Profiler and WGSL Preview panels, possibly as an extension of the GPU
      Monitor.
- [ ] **GPU device lost in Spire Play** (Intel Iris Xe, D3D12, `DXGI_ERROR_DEVICE_HUNG` / TDR): "solved for now"
      (user, 2027-01-02) after the particle pool, the rebuild of stale game modules, the GPU load protection, the
      particle overdraw limit, the split labelled submissions and the shader bounds; the cause is not confirmed.
      If it returns, the device-lost text lists the last submissions (the unfinished one names the pass);
      `?gpu=noparticles,nolights,noshadows,noocclusion,onesubmit,noprotection,adaptive` and *File > Load demo >
      Spire GPU tests* help to bisect.
- [ ] Editor follow-ups: project shaders (loading, hot reload); dropzone target areas drawn by ImGui (today an
      HTML overlay); upload pause and cancel.
- [ ] Later (user, 2027-01-02: the editor loads fast enough now): shorter start-up (the 480 ms main() task:
      pipelines in the background, lazy panel resources).
- [ ] M10 (Architecture 20, 22; discuss first): material editor; configurable skybox; game code services
      (persistent storage, audio, character controller, overlap/shape queries); 2D mode (2D scenes, orthographic
      editor view, sprites, atlases, tilemaps, 2D physics; Architecture 7.7); touch and gamepad input for the game
      UI; CBT tessellation (compute model of the two tessellation stages, Architecture 6.3); SolidMesh and its
      closed-surface constraint; experimental curve and surface representations; row/column insertion on
      surfaces; surfaces from curves (loft, Coons) inheriting the parametrization; control point row/box
      selection. Spire's gaps 5–8 ([games/Spire.md](games/Spire.md)) are here.

## Findings worth remembering

- Jolt is built without RTTI: code that includes its headers needs `-fno-sanitize=vptr` under UBSan, or the
  link misses `typeinfo for JPH::...`. Jolt needs a 1 MB stack on the web (`-sSTACK_SIZE=1MB`).
- WGSL host-shared structs: no `vec3` padding fields (a `vec3u` aligned to 16 bytes shifted every material
  read); use scalars.
- On the web a released WebGPU handle's id is reused by the next object: caches hold the object, never
  compare raw handles.
- The browser binding validates `depthClearValue` even with a Load op (the C++ default NaN fails).
- The default limit of 8 storage buffers per stage is easy to hit (the culling pass is at it).
- The derivative-based cotangent frame must keep the sign of `dot(N, cross(dpdx, dpdy))`, which flips
  between OpenGL and WebGPU screen space (inverted relief otherwise).
- `ImGuizmo::BeginFrame()` must be called every frame, and `IsUsing`/`IsOver` queried inside the gizmo's ID
  scope. ImGui's time-based fades stall with frame-count-based lazy redraw: keep drawing 0.75 s after input.
- ImGui 1.93: `AddPolyline(points, n, col, thickness, flags)`; `AddConcavePolyFilled` falls back to a box on
  degenerate input. clang (web CI) warns on concatenated string literals in array initializers
  (`-Wstring-concatenation`): parenthesize them.
- Firefox's WebGPU rejects views of resizable ArrayBuffers: no `GROWABLE_ARRAYBUFFERS` in shipped builds.
- libc++ cannot be linked into a side module (weak definitions become imports), so game code uses only the
  header-only standard library. Emscripten 7 uses the libc++ ABI namespace `std::__2`.
- A shared-memory side module initializes its data once; instantiating it on a worker re-runs neither data
  nor constructors. A JS exception that ends a module call can unwind engine frames, so the wrappers save
  and restore the engine's stack pointer.
- `-pthread` on a side module pulls in TLS imports; `-matomics -mbulk-memory --shared-memory` does not.
- Tests must not pump a fixed number of iterations waiting for a worker (a slow WASM worker start broke
  CI): bound by time instead.
- The arc-length parametrization's fixed-point iteration diverges on zigzag data: stop when the change grows.
- A file the pages load must be copied in `server/scripts/build-client.mjs`: an ignored local copy in
  `server/public/` hid that `VerteronDisplay-Regular.woff2` never existed (the deployed pages had no Verteron
  Display until 0.8.1); `server/test/staticAssets.test.ts` checks it now.
- A game module built by an older engine can hang the GPU (the Spire TDRs in an old project): modules carry
  an engine stamp (`build/game.engine`) and are rebuilt on open; the compiler cache key includes the engine.
- Re-creating a GPU buffer and its bind groups several times a second (emitters that come and go) coincided
  with the TDRs: particles use one pool with stable per-emitter slices.
- WebGPU cannot cancel submitted work and has no time limit; Windows resets the GPU after ~2 s (TDR). Keep
  every submission short; GpuLoadGovernor lowers the quality when submissions get slow.
- ImGui attaches drag sources, drop targets and context menus to the last item: put them right after the tree
  node, not after buttons drawn on the same row.
- Chrome's EditContext (Monaco) focuses a plain div: the engine's keydown handler must treat it as a text field.
- Animated SVG stops while the main thread is blocked (animated WebP/GIF keep playing).
- The website's cross-document view transitions reject a promise in pages that do not opt in: the editor shell
  opts out and ignores the abort.
- Hidden game UI buttons must be cleared every frame, or `clicked` sticks.
- `npm test` in server/ runs `dist/`: build (`tsc` + `scripts/build-client.mjs`, which also writes
  `generated/site.json`) first, or stale output fails most tests.
- The Installer only considers SemVer tags (`sdk-v*` releases never look like app updates) and passes env
  values only through `.env.production`; `deploy.json` carries no version (the Installer reads `/healthz`).

## Releases

- `vX.Y.Z`: set `CMakeLists.txt` `project(VERSION)`, `server/package.json` (+ lock) and
  `server/src/config.ts`, add a section to `deploy/release-notes.md`, push the tag; `.github/workflows/
  release.yml` builds, tests, health-checks the image version and publishes the Installer assets. A `-pre`
  suffix makes a pre-release.
- `sdk-vX.Y.Z` (= `sdk/VERSION` = the `VT_SDK_VERSION_*` macros = the first line of `deploy/sdk-releases.txt`,
  which the website's download page reads): `.github/workflows/sdk-release.yml`.

| Version | Date | Content |
|---|---|---|
| v0.0.1 | 2026-12-28 | first test release (M0–M4) |
| v0.0.2 | 2026-12-28 | M5 game code, compiler image |
| v0.0.3 | 2026-12-28 | ABI 3 (`ParallelEach`), background compilation, slim images |
| v0.1.0 | 2026-12-29 | M6 export; SDK 0.2.0 |
| v0.2.0 | 2026-12-29 | M7 curves and surfaces (G1–G5); SDK 0.3.0 |
| v0.2.1 | 2026-12-30 | editor review fixes, full screen, hiding, icons, `/browser-check` |
| v0.2.2 | 2026-12-30 | curve and surface parametrization, engine version dialog, movable code editor |
| v0.3.0 | 2026-12-30 | M8: Jolt physics; SDK 0.4.0 (ABI 5) |
| v0.4.0 | 2026-12-30 | M8: keyframe animation; SDK 0.5.0 (ABI 6) |
| v0.5.0 | 2026-12-30 | M8: game UI, keyboard and mouse input, scene physics; SDK 0.6.0 (ABI 7) |
| v0.6.0 | 2026-12-31 | M8: GPU particles; SDK 0.7.0 |
| v0.7.0 | 2026-12-31 | M8: game flow for game code, File > Load demo, Spire plan; SDK 0.8.0 (ABI 8) |
| v0.7.1 | 2026-12-31 | fix: bind mounts for Installer 0.6.1+ |
| v0.8.0 | 2026-12-31 | Spire improvements, Play input focus, Import project on /projects, server survives a lost database; SDK 0.8.1 |
| v0.8.1 | 2026-12-31 | File > Import project, loader trace, lost GPU device reason; SDK 0.8.1 |
| v0.8.2 | 2026-12-31 | animated WebP loader |
| v0.8.3 | 2027-01-01 | new website; Shift+Esc, import window, Output Log selection, lost-device diagnostics, Spire fixes; releases experimental unless stable |
| v0.8.4 | 2027-01-01 | fix: projects open again (view transitions); website updates |
| v0.8.5 | 2027-01-01 | Spire menu on P, `?gpu=` diagnostics |
| v0.8.6 | 2027-01-01 | fix: hidden UI buttons stayed clicked; game mouse from input events |
| v0.8.7 | 2027-01-01 | Spire GPU test variants |
| v0.8.8 | 2027-01-02 | particle pool with stable per-emitter slices |
| v0.8.9 | 2027-01-02 | stale game modules rebuilt (engine stamp), Force rebuild, typing in the code editor fixed |
| v0.9.0 | 2027-01-02 | central sign-in with the Installer's auth module (Installer 1.3.0, auth 1.3.0), Outliner drag/context menu, entity clipboard, SVG loader again |
| v1.0.0 | 2027-01-02 | **first stable release**; SDK 1.0.0 (stable, module ABI 8) |
