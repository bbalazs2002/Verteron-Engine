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
| M0 — skeleton | done |
| M1 — core (memory, jobs, ECS, reflection, assets, module loader prototype) | done |
| M2 — GPU scene and renderer | done |
| M3 — editor | done |
| M4 — server and persistence | done; manual browser check open |
| M5 — game code (SDK, compiler, hot reload) | done; manual browser check open |
| M6 — export and deployment | released in v0.1.0; first deployment open |
| M7 — curves and surfaces | released in v0.2.0 (SDK 0.3.0); fixes in v0.2.1; parametrization in v0.2.2; done |
| M8 — game features | done: Jolt physics (v0.3.0, ABI 5, SDK 0.4.0), keyframe animation (v0.4.0, ABI 6, SDK 0.5.0), game UI basics, scene physics settings and keyboard/mouse input (v0.5.0, ABI 7, SDK 0.6.0), simple GPU particles (v0.6.0, SDK 0.7.0); game flow and assets for game code (v0.7.0, ABI 8, SDK 0.8.0); rotation lock and ambient light (v0.8.0, SDK 0.8.1); next: 1.0.0 (a finished game can be made with it) |
| M9 | not started (Architecture 20) |
| M10 — collection point (to be split later) | not started, discuss first: game code services (persistent storage, audio, rotation lock and character controller, overlap/shape queries); 2D mode (2D scenes and an orthographic editor view, instanced sprites, atlases, tilemaps, 2D physics; Architecture 7.7); game UI touch and gamepad input; CBT adaptive tessellation with a compute model of the two tessellation shader stages (Architecture 6.3), SolidMesh, CBT + SolidMesh adjacency, the curve and surface options of Architecture 22, control point row/box selection |

### Open items

- [x] **Projects did not open after v0.8.3 (user, 2027-01-01):** "Transition was aborted because of invalid state.
      ViewTransition opt-in disabled". The new website opts into cross-document view transitions
      (`@view-transition` in site.css); arriving in the editor, which does not, the browser aborts the transition
      and its rejected promise reached the shell's unhandledrejection handler as a fatal error. The shell now opts
      out (`@view-transition { navigation: none; }`), skips the transition in `pagereveal` (in `<head>`) and
      ignores such aborts.

- [x] **GPU load protection, particle overdraw limit, GPU Monitor (user, 2027-01-02):** the Intel Iris Xe TDRs
      (the user's dump analysis: 0x141 in igdkmdn64.sys, chrome.exe, a `DMA_RENDER_RCS_UMD_DX_COMPUTE` buffer; no
      pass named). The user: losing the GPU must not be allowed while the engine runs; stalling or a reload is
      acceptable. Particles: at most 35% of the viewport height, fade out near the camera (draw.wgsl).
      `render/GpuLoadGovernor` + submission timing in `GpuResources` (editor and player): at most 3 unfinished
      submissions, a submission over 250 ms lowers the rendering one level (fewer particles, none, no shadows,
      directional only), calm raises it back. GPU Monitor panel with the adaptive particle budget (diagnostic).
      Honest limit: work cannot be cancelled once submitted; one submission jumping over 2 s at once is not caught.
- [x] **Split submissions with labels (user, 2027-01-02):** suggested by the user's dump analysis; each scene pass
      (each compute stage too) is its own labelled submission in the editor, and the device-lost text lists the last
      16 submissions with their times, so the unfinished one names the pass. `?gpu=onesubmit` turns it off; the
      player keeps one submission and logs the list. Frames in flight are now counted by frame-end submissions.
- [x] **Shader safety fixes (user, 2027-01-02; done the same day):** every loop below now has a constant bound;
      GpuGeometry refuses NURBS the GPU cannot evaluate (degree > 15, too few points, wrong knot count) and
      ConemapLibrary cleans NaN / out-of-range heights and `maxTangent` before generating. Found while reviewing loops
      for a NaN or huge bound during the Intel GPU timeouts; none of them runs in Spire Play.
      - `geometry/nurbs.wgsl`, `curve_eval.wgsl`, `surface_eval.wgsl`: `j <= degree` loops have no constant cap
        (the arrays hold 16 = NURBS_MAX_DEGREE + 1); `nurbs_find_span` with 0 control points has
        `last = 0xFFFFFFFF`. GpuGeometry (UploadCurve/UploadSurface) does not clamp degree or count either.
      - `relief/conemap_generate.wgsl`: one dispatch for the whole layer; a NaN height or a huge `max_tangent`
        defeats the early exit and scans the full map (N^3): a certain timeout, at model load only.
      - `forward.wgsl:163` (`cluster_count` read from a buffer), `shadows.wgsl:59` (`count` from the light buffer),
        `light_clusters.wgsl:46` (`light_count`), relief `steps`: bounded in practice, no `min()` with a constant.
- [ ] **GPU device lost in Spire Play (user, v0.8.0, Chrome 159 on Windows):** (user 2027-01-02, local environment with the
      GPU load protection, overdraw limit and split submissions: "solved for now"; the cause is not confirmed.)
      Pressing Play with Spire loaded
      loses the device and afterwards `requestAdapter()` returns null until the browser restarts (the GPU
      process crashed); the demo scene is fine. Not reproduced yet; waiting for the console line
      "WebGPU device lost (...)" / the page's reason and `chrome://gpu` Log Messages. Suspects: what Spire
      Play adds over the demo (game UI pages, the game camera with near plane 0.05, the game module).
      Second report (v0.8.2, 2027-01-01, Intel Iris Xe, D3D12, driver 32.0.101.7026): `DXGI_ERROR_DEVICE_HUNG`
      (a GPU timeout, TDR) once after the game's Play button and once on a shot; the adapter came back without a
      browser restart. Both moments ask for the pointer lock, and v0.8.0 (the first report) started asking for
      raw movement (`unadjustedMovement`); the engine's GPU code barely changed since v0.7.1 (no report there).
      Not proven. Diagnostics added: the lost message and the console name the mode, the scene size and how long
      before the loss the pointer lock was asked for; `?rawpointer=0` asks for the plain lock, to compare.
      Third report (v0.8.4, 2027-01-01): lost on a shot twice, also with `?rawpointer=0` (1.7 s and 4.4 s after
      the lock request): the pointer lock is ruled out. The tracer showed, the muzzle flash probably not. A shot
      adds a cloned mesh (tracer), a point light and a particle emitter (the particle buffer is re-created when
      the emitter set changes); Play starts the particles too (Edit mode draws only selected emitters). Code
      reading found no unbounded loop. Diagnostics added: the lost message says how many frames before it the
      drawn meshes, lights and emitters last changed; `?gpu=noparticles,nolights,noshadows,noocclusion` turns
      those parts off, to bisect.
- [x] **Stuck click and frame-bound input (user, v0.8.5, 2027-01-01):** a shot "stuck", and the log showed
      "button 0 clicked" (Play) in every frame: the main menu's Play hid its page, and UpdateUiInput only
      updated laid-out (visible) buttons, so `clicked` stayed true; Spire re-entered Playing every frame
      (pointer requests, page and camera switches every frame). That also explains the menu that flashed and
      vanished after Escape. Fixed: every button and slider is cleared first. The game's mouse no longer comes
      from the ImGui frame: button, move and wheel events go straight to GameCodeController, a delivered press
      always gets its release, and UiPointer carries press/release edges (a click between two frames counts;
      the runtime uses them too). Spire's log calls used `%` instead of `%d`/`%s`.
- [x] **GPU hang on shots, bisected with Spire variants (user, v0.8.6, 2027-01-01):** DXGI_ERROR_DEVICE_HUNG
      still after a shot or a long run (Intel Iris Xe, D3D12); `?gpu=` runs were inconclusive (`nolights` hung,
      the others survived once; lights had not changed for 4062 frames). The user's idea: Spire variants, each
      without one feature. *File > Load demo > Spire GPU tests*: No particles, No game lights, No relief (no
      cone step ray march), No shot effects, Minimal; the editor rewrites the copied scene/materials and the HUD
      names the variant. Results (v0.8.7): Minimal, No shot effects, No relief, No particles played through;
      No game lights hung twice in three runs. The common factor of every hang: particle emitters that come
      and go (the muzzle flash and explosion copies). ParticleRenderer created a new particle buffer (and new
      bind groups, resetting every particle) at each such change, several times a second while shooting.
      Fixed: one pool with stable per-emitter slices (render/ParticleSlices, unit-tested): slices only for
      drawn emitters, best-fit reuse of freed ranges, repacking before growing, a smaller pool when at most a
      quarter is used, released after ~600 frames without emitters (the user asked for no wasted memory and
      no early reservation); a new slice is cleared by its first dispatch.
      v0.8.8 (user, 2027-01-02): a new project plays the full Spire through, repeatedly, also after reloading
      demos in the same page; the user's old project (made with the first engine, moved through many engine
      versions) hung even when only opened and played. Cause: the project's stored `build/game.wasm`, built by
      an older engine, kept running (the editor never rebuilt it on open). After a recompile (a comment added to
      every file, so no cached object was used) it played through. Ctrl+B before that took all 6 objects from
      the cache; the key already covered the toolchain, the SDK headers' content and the flags, so whether that
      build alone would have helped is not known. Fixed: the module stamp
      (`build/game.engine`, rebuilt on open when it differs from the running engine), the engine version in the
      compiler's cache key, *File > Force rebuild*. Whether the particle pool was also needed is open; it stays.
- [x] **Local test environment (user, 2027-01-02):** GitHub releases take too long for every small change; the
      user tests on their own Windows machine with Docker. `local/` (compose.yml, Dockerfile with its own
      .dockerignore, start.ps1, README.md): the editor and player compiled from source in the pinned
      Emscripten image (cache mount), the app, the sign-in stand-in (devAuth with DEV_AUTH_HOST/URL and stable
      ids), PostgreSQL, the compiler as an option. The user asked that it never gets into a release and that
      releases stay minimal: the release images' .dockerignore sends nothing from local/, release.yml checks
      that the image has no dist/test and no local. CI input `local` (not in `all`): build, start, sign in.
      The first real run is on the user's machine.
- [x] **Outliner groups, dragging and context menu (user, 2027-01-02):** groups (*Create > Group*, Ctrl+G) and
      a context menu existed, but the row's drag source, drop target and context menu were attached to the eye
      button drawn after the tree node (ImGui uses the last item), so dragging onto a group and right-clicking
      worked only on the eye. They now follow the tree node. New: the entity clipboard (Cut / Copy / Paste,
      Paste as child; Ctrl+X/C/V, Edit menu), editor/core/EntityClipboard, tested.
- [x] **Loader back to the SVG logo (user, v0.8.9, 2027-01-02):** the WebP loader showed a broken-image
      placeholder before the intro arrived and still stuttered. The user asked for the original: the animated
      SVG (sharp, shown at once, preloaded), accepting a short pause during start-up. The shell is the 242b94a
      loader again (main() waits until the logo is painted, at most 1.5 s) with the later view-transition
      handling kept; the WebP files and the Loader logo workflow stay, unused.
- [x] **No typing in the code editor (user, v0.8.8, 2027-01-02):** Backspace and Ctrl+Z worked, characters
      did not. Monaco takes text through Chrome's EditContext API: the focused element is a plain div, so the
      engine's keydown handler did not see a text field and prevented the default action, which stops the text.
      `vt_html_text_focus` now also counts elements with an `editContext` and anything inside `#vt-code`.
- [x] **Spire menu not on Escape (user, 2027-01-01):** Escape kept failing (the browser keeps it while the
      pointer is locked). The menu is on P (P resumes too), the HUD shows "P  Menu" in the lower right corner,
      the guide and Spire.md say why; button clicks are logged.
- [x] **Loading animation stutter:** `?trace=loader` (v0.8.1, user) showed one 480 ms long task right after
      "runtime initialized" (main(): device, shaders, pipelines, scene) at 1.3 s into the intro. A test page
      showed animated WebP/GIF keep playing while the main thread is blocked, SVG does not; the loader is now
      an animated WebP intro + seamless loop (Loader logo workflow), and main() starts at once again.
- [x] **Next release (user, 2027-01-01, no release of its own), released in v0.8.3:** the re-rendered loader intro (3c3d5b8), in
      which the grid stays flat until the particle lands; v0.8.2 shows it bent from the start (the renderer
      did not seek the SVG's SMIL clock), and the intro shown only once fully downloaded (user: it restarted
      before the V was drawn; Chrome plays a half-downloaded animated image). Mention both in the notes.
      Also in it (user feedback on v0.8.2): Shift+Esc only; the import's blocking window; the Output Log's wrapping,
      selection, Copy / Copy all; the lost-device diagnostics; Spire fixes (Escape only pauses, P resumes, weaker
      ambient light, the handrail ends at the last stone, the hint about the blue target and the lift).
- [ ] Shorter editor start-up: the 480 ms main() task (createRenderPipelineAsync / compute pipelines in
      the background, lazy panel resources) would let the editor appear sooner.
- [x] **Next round (user, 2026-12-31), done 2027-01-01:** in the editor's Play mode the mouse and keyboard are released with
      **Shift+Esc** only; remove Ctrl+Shift+Esc and Shift+F1 (`EditorApp.cpp` KeyEvent, the viewport overlay
      and status texts, Architecture's Editor Play input paragraph, Spire.md, the tests). Mind that the plain
      Esc opens the game menu and the browser's Esc ends the pointer lock.
- [ ] 0.2.n: review the existing features end to end and fix what is found, before new work.
- [x] First deployment through the Installer: installed on a server and updated several times; works.
- [x] Deployment follow-up: the volume backup problem was fixed in Installer 0.5.5; Installer 0.6 refuses
      named volumes, so v0.7.1 moved `blobs` and `compile_cache` to bind mounts below `${DATA_DIR}` and
      runs both services as `${APP_UID}:${APP_GID}` (the update copies the old volumes once). To check on
      the server: the update from 0.7.0, then the projects open and a game code build works.
- [x] Spire improvements (user feedback): the pillar's collision is a 16-sided prism of boxes (the capsule's
      round foot let the player walk into it) and the player body has the new rotation lock
      (`RigidBody::lockRotation`; resetting the rotation every frame teleported the capsule into walls);
      `LightType::Ambient` (SDK 0.8.1, scene sum or the 0.02 default) and an ambient light in the tower; gravity
      x2 for the player; the main menu's controls on two lines; menus and HUD grouped; muzzle flash and tracer;
      the handrail follows the stones to landing 1; the finish trigger covers the crown; Escape opens the menu
      (the duplicate Escape after the pointer release is ignored). Editor Play: Ctrl+Shift+Esc / Shift+F1 give
      the input back to the editor, a viewport click returns it; raw pointer-lock movement against Chromium's
      jumps. M10: configurable skybox. Tests: the pillar blocks (native physics and the game as a WASM
      fixture), shots, Escape, the finish page.
- [x] Server: a lost database connection no longer ends the process (server/src/db/pool.ts): the pool has
      an `error` listener (idle clients), checked-out clients get their own while in use (`withClient`,
      `transaction`), and a broken client is destroyed instead of going back to the pool. Requests fail
      meanwhile, `/healthz` reports the database as not ready, and the pool reconnects by itself.
- [ ] Manual verification of the 1.0.0 release candidate (v0.6.0); the plan is below.

### Manual verification of the 1.0.0 release candidate (v0.6.0)

Done by the user in a real browser with a GPU on the deployed server (2026-12-31):

- [x] Project management (create, open, save, reopen).
- [x] Physics in Play (bodies, collisions, gravity).
- [x] Deployment through the Installer, updates included (see the volume follow-up above).

Still to do; each line is a short test, pass when the expected result happens:

- [ ] **Game code** (Monaco): open `src/game.cpp`, change a constant (for example the move speed) → the
      automatic build runs, the change shows in Play without a reload, the game state survives the hot
      reload; add a syntax error → the error appears in the Output Log with file and line, the previous
      module keeps running; fix it → the build is green again.
- [ ] **Input:** Window > Input lists Move X / Move Z with their bindings; in Play the arrow/WASD keys move
      the starter object; change a binding → it takes effect in the next Play; add an action and use it with
      `game.Action("Name")` → the "used in N places" count goes up; remove a used action → the warning
      dialog appears; an action asked for by the code but not defined shows up with Define.
- [ ] **Animation:** add keyframes to an entity (position, rotation, a colour), Play → it plays and loops as
      set; Stop → the scene is back to its edit state.
- [ ] **Particles:** Create > Particle emitter; selected in Edit mode it previews, deselected it disappears;
      change rate, colours, blend in Details → the preview follows; Play → every emitter runs, Pause freezes
      them, Stop → they start empty; set `burst` → one burst in Play.
- [ ] **Game UI:** create a Button and a Slider, Play → hover/press states, the slider drags, the game code
      reads them; opaque UI hides the scene behind it; window resize keeps the anchors.
- [ ] **Export:** ZIP export of a project with code, physics, input, UI and particles; unzip and serve it
      with any static server → the game starts without the editor and behaves as in Play.
- [ ] **Local folder** (Chromium-based browser): File > Open local folder on a project made with `vt new`;
      edit a file in a native IDE → the editor picks it up; change the scene in the editor → the file on
      disk changes; `vt build` / CMake builds the module the same way as the editor.
- [x] **Animation** (verified 2026-12-31).
- [x] **Export and upload:** project and game export, file upload (verified 2026-12-31). Follow-ups done:
      the Uploads panel names the destination folder, the zip names end in `-project` / `-game`,
      File > Upload files (was Import files), Import project on /projects, preloaded loading animation.
- [x] **Leftovers from earlier checks:** dropzone upload, the engine version dialog, the `/browser-check`
      page, moving/resizing/full screen of the code editor window (verified 2026-12-31).
- [ ] Hidden-tab autosave.
- [ ] **Import project into the open editor** (v0.8.1): File > Import project (.zip) → the warning appears,
      "Save and choose the zip..." saves first ("Before import" in the saves), the zip's files replace the
      project, the scene reloads, the import is an autosave; an exported game zip is refused.
- [ ] **Spire after the improvements** (v0.8.0; user 2027-01-01 on v0.8.2: the pillar blocks, menus and HUD are
      right; ambient too strong, shooting did not work, the handrail should end one platform earlier, the gap at
      the blue target could not be crossed, Escape gave the mouse to the editor and the menu closed at once).
      After the next release check: weaker ambient, shooting (the Output Log shows "Spire: ..." lines for the
      pointer requests, pauses and hits), the handrail ends at the last stone, the blue (key) target raises the
      lift over that gap (the crates checkpoint now says so), Escape opens the menu and it stays, P or Resume
      continues, Shift+Esc gives the input to the editor, the finish trigger on the crown and the victory menu.
- [ ] **Output Log** (next release): long lines wrap; click / Shift+click / Ctrl+click select lines, Ctrl+C
      and the context menu copy them, Copy all copies the whole log.
- [ ] **Import window** (next release): File > Import project shows a blocking window until the import ends.
- [ ] **Loading screen** (v0.8.2): the logo plays without stalling on desktop Chrome; after the next release
      also: the grid stays flat until the particle lands, the intro does not restart before the V is drawn.

A sample game plan that also tests the developer path without engine changes: [games/Spire.md](games/Spire.md)
(its gaps 1–4 are closed by SDK 0.8.0, 5–8 are in M10).

Anything that fails is fixed and released as 0.6.n; 1.0.0 follows when the list is clear.

### Open items (continued)

- [ ] **Next round (user, 2027-01-02):** Profiler and WGSL Preview panels, possibly as an extension of the GPU
      Monitor.
- [ ] Editor follow-ups: project shaders (loading, hot reload); dropzone target areas drawn by ImGui (today an
      HTML overlay); upload pause and cancel.
- [ ] Later (user, 2027-01-02: the editor loads fast enough now): shorter editor start-up (see above).
- [x] The editor shell's error page links `/browser-check` when served by the app service (bootstrap
      `browserCheckUrl`; done 2027-01-02).
- Manual verification of the 1.0.0 plan: done by the user (2027-01-02).
- M10 (Architecture 20, 22; discuss first; a collection point to be split later): material editor;
  configurable skybox; game code services
  (persistent storage, audio, rotation lock and character controller, overlap/shape queries); 2D mode (2D scenes,
  orthographic editor view, sprites, atlases, tilemaps, 2D physics); touch and gamepad
  input for the game UI; CBT tessellation (compute model of the two tessellation
  shader stages); SolidMesh and its closed-surface constraint; experimental curve
  and surface representations; row/column insertion on surfaces; surfaces from curves (loft, Coons)
  inheriting the parametrization; control point row/box selection.

## What exists (by milestone)

**M0.** CMake presets (native, web, asan), pinned dependencies (GLM, tinyobjloader, GoogleTest, stb_image,
ImGui 1.93.1-docking, ImGuizmo), platform layer (web adapter, headless native adapter), `GpuContext`
(emdawnwebgpu), HTML shell with environment checks and a fatal-error page, `tools/serve.py`, CI.

**M1.** `MemoryTracker`, `LinearArena`, `PoolAllocator`, `HandlePool`, `RangeAllocator`,
`InplaceFunction`, `JobSystem`, reflection (`VT_COMPONENT`/`VT_FIELD`), archetype ECS (16 KB SoA chunks,
column change versions, `ParallelEach`), `CommandQueue`, OBJ/MTL importer, `AssetStore`, `AssetDatabase`
(GUIDs, `.meta`), JSON parser and writer, `FieldSerializer`, memory statistics (`MemoryStatsRegistry`),
module loader prototype (Architecture 11.4).

**M2.** WGSL preprocessor with source maps (Architecture 9); `GpuResources` / `DeferredReleaseQueue` /
`GpuBufferArena`; GPU scene (`SceneSync`, `GpuScene`, per-level transform propagation); mesh pool; compute
frustum and two-pass Hi-Z culling into indirect draws; Blinn-Phong forward (`IShadingModel`); HDR + ACES;
clustered forward+ lights; shadow atlas (cascades, spot, point cube faces, PCF); cone step mapping and linear
search (tileable cone maps, GPU generation checked against the CPU); height maps from images; debug views;
`ModelUploader`; the runtime demo scene with CI screenshots.

**M3.** Panel system and shell, Verteron theme (Inter, JetBrains Mono, DPI scaling, interface size),
viewport (camera, GPU picking, outline, grid, icons, HUD), ImGuizmo gizmos, Outliner, Details, Content
Browser, Output Log, Compute Passes, undo/redo, Play mode, lazy redraw, headless editor tests, CI self-test.

**M4.** `SceneSerializer` (`verteron.scene` v1); the editor's project session, File menu, saves, autosave,
local folder, Monaco overlay, uploads; the server (Fastify, EJS, password auth, sessions, CSRF, blobs with
proof of possession, saves, chunked uploads, quota, GC, `/healthz`, memory and Postgres stores); browser
client; deployment files; CI end to end (project save and load). `/browser-check` page (2026-12-30): WebGPU
adapter and device with a compute pipeline, WebAssembly features (validated byte probes), cross-origin
isolation, SharedArrayBuffer, workers, Web Crypto; optional storage, clipboard, Fullscreen, File System
Access; plain-text report.

**M5.** Module ABI 1–3 (`sdk/include/verteron/abi.h`), header-only SDK, `ScriptHost` and `GameCode` (hot
reload with state transfer, trap-safe calls, `PendingComponent`), `GameCodeController`, `BuildService`,
compiler service (source policy, object cache, import check), per-thread instantiation and `ParallelEach`,
asynchronous compilation, SDK for local builds (`vt`, CMake package, `sdk/module-flags.json`), CI end to end
(starter code built by the real compiler, hot-loaded, checked in Play mode).

**M6.** Player (`runtime/PlayerApp`), `Camera` component, `game.pak` (same golden bytes in C++ and
TypeScript), *File > Export game*, `HOSTING.md` and `serve.py` in the package, game view in Play mode, SDK
0.2.0 (`vt export`), CI export checked in headless Chrome.

**M7 — curves and surfaces (Architecture 8).**
- G1: NURBS core in double: curves and tensor-product surfaces, derivatives, normals with a fallback,
  Bezier split, degree elevation and reduction (Forrest), knot insertion (Boehm), interpolation (A9.1 with
  a banded solver; cyclic for closed curves), surface interpolation, arc length table, closest point, the
  `.vtcurve` / `.vtsurface` files.
- G2: `GeometryLibrary`, `GpuGeometry` (compute on change; surfaces straight into the mesh pool),
  `CurveLineRenderer`, `ProjectGeometry`, demo Dune surface and Orbit Track; the runtime CI compares the GPU
  surface with the CPU (max error ~1e-6).
- G3: editor creation menus, control points in the viewport, Details section, every edit one undo step,
  files written on save, hot reload (`CurveEditing`, `GeometryEditor`).
- G4: `CurveSweep` (rotation-minimizing frames, seam angle spread over closed curves) and `PathFollower`
  (constant speed by arc length).
- G5: module ABI 4 curve queries, SDK 0.3.0, the starter `Rider` follows `assets/curves/Path.vtcurve`.
- Demo mode shows the project features disabled with explanations (sample project, Code Editor preview,
  Uploads panel).
- 0.2.1 review fixes: no selection in Play; file manager in Content Browser > Files (`ProjectFiles`,
  `FileManagerView`); Monaco loading screen; camera speed for pan and dolly; non-text files described in the
  Code Editor; View > Icons; full screen (top bar, View menu, Shift+F11); maximize a panel (Shift+Space,
  Window menu, the button on the panel's tab); hiding (`Visibility`: editor-only eye in the Outliner,
  *Hidden in game*); Tabler icon subset (`VerteronIcons.ttf`, `IconsVerteron.h`, centred by the glyph box);
  the wordmark in Verteron Display.
- Parametrization (2026-12-30, Architecture 8.6): `ParameterSpacing` (uniform, chord length, centripetal
  with an exponent, Foley–Nielson, arc length, manual intervals) for curves and per surface direction; an
  optional parameter domain; knots from the control polygon; resampling by arc length; Details controls;
  file fields `exponent`, `intervals`, `domain`.


**M8 — game features (Architecture 5.8, 6.4, 10, 20).**
- Physics: Jolt v5.7.0 in `vt_physics` (`PhysicsScene` behind `IPhysicsWorld`); `RigidBody` and `Collider`
  in `vt_core`; ECS sync, fixed 60 Hz steps, write-back under parents, raycast, contacts, forces; editor Play
  mode, *Create > Physics*, collider outlines; module ABI 5 / SDK 0.4.0 physics calls.
- Animation: `engine/animation` (clips of reflected-field tracks, step / linear / smooth, quaternions on the
  short arc; `.vtanim` via `ProjectAnimations`; `Animator` component and system after the game code, before
  physics); editor *Animation* panel (Animate, preview time, Key transform / Key field, track timeline,
  undoable clip edits); ABI 6 / SDK 0.5.0 `vt::Animator`, `vt::FindAnimation`, `vt::AnimationDuration`.
- Game UI: `engine/ui` (UiRect / UiPanel / UiText / UiButton / UiSlider; layout in 1080-tall UI pixels, input
  before the game code, SDF font baked from Inter with stb_truetype); `UiRenderer`: the UI layer first (opaque
  rectangles into the depth at the near plane before the 3D passes: early-Z and Hi-Z skip what they hide), the
  quads after tone mapping; editor *Create > UI*, *View > Game UI*; SDK 0.6.0 components.
- Editor fixes (Architecture 12.7): Ctrl/Cmd+C/V/X in ImGui text fields (paste event read by ImGui's own
  paste, the selection published to the copy/cut event); Outliner groups (*Create > Group*, Ctrl+G, dragging
  a selected entity moves the selection); the entity type in the Details header; Camera Preview panel (the
  shared SceneRenderer in its own submit after the main one, at the viewport's size); *Create > Camera*;
  no selection in Play and Pause (Play clears it; neither the Outliner nor the viewport selects).
- Scene physics (Architecture 6.4): `ScenePhysics` in the scene file ("physics": gravity direction and
  strength, global forces with acceleration/force modes); `PhysicsScene::SetScenePhysics` applies the forces
  every step; editor Physics panel (Window > Physics, + Add global force), undoable, live in Play, restored
  on Stop; the player reads it too.
- Keyboard and mouse input (Architecture 11.6, module ABI 7): `InputState` (keys, buttons, pressed/released per
  frame, position, delta, wheel); every action is described in the project's input map `settings/input.vtinput`
  (name, button/axis, description, bindings; no code registration), game code asks by name
  (`game.Action("Jump")`, `vt::Action`); direct queries, `vt::LockPointer`; exported with the game; starter map
  for new projects and `vt new`. Editor Input panel (Window > Input): all actions alike (rename, kind,
  description, + Key capture, + Mouse, axis scale), usage count from scanning src/ (string literals, places in a
  tooltip), any action removable with a confirmation when the code uses it, "asked for by the code, not defined"
  list with Define; undoable and live in Play. A smarter usage scanner (C++ analysis instead of string literals) is listed
  as a development opportunity (Architecture 22).
- Simple GPU particles (Architecture 6.5): `ParticleEmitter` component (rate, burst, lifetime and speed ranges,
  cone, shape radius, acceleration, drag, start/end size and colour, additive/alpha); `ParticleSync` decides the
  spawns on the CPU; `ParticleRenderer` simulates (one compute dispatch per emitter, PCG random) and draws
  camera-facing quads into HDR after the forward pass; editor Create > Particle emitter, Edit mode previews the
  selected emitters, Play runs all; the demo's sun has flares; SDK 0.7.0 `vt::ParticleEmitter`.
- Game flow and assets for game code (Architecture 11.1; SDK 0.8.0, module ABI 8), found missing by the Spire
  plan (games/Spire.md): `Clone` (entity with its subtree, deferred like Add; `CopySubtree` in
  scene/Hierarchy, also used by the editor's Duplicate), `FindMesh` / `FindMaterial` (AssetCatalog names),
  `ResetScene` (editor: the Play snapshot, `EditorContext::RestartPlay`; player: the snapshot taken when the
  game starts; new physics, no particles, Start again), `SetTimeScale` / `TimeScale` (world systems, physics,
  particles and `DeltaTime` scaled; `VtFrame::unscaledDeltaTime`), and `vt::Visibility`, `vt::MeshRenderer`,
  `vt::Light`, `vt::Spin` in sdk.h. Architecture 22 gained SDF implicit shapes (correct depth), spatial
  partitioning for collision detection and bounding geometry; M10 gained 2D mode and the game code services
  the plan still lacks.
- File > Load demo > Demo / Spire. Spire (demos/spire, games/Spire.md): the first-person sample game written
  only against the SDK (menus, pause, settings, player, shooting, explosions from cloned templates, key
  targets, checkpoints, HUD), its level generated by tools/spire/build_spire.py; the editor embeds it and
  copies it into the open project after a confirmation. Tests: the files load, the game runs as a WASM
  fixture from the menu to a Restart. Not playtested in a browser yet. Architecture 22: name
  lookups (FindMesh, FindMaterial, ...) resolved to ids at export as a development opportunity. Every editor window opens from the Window menu (sorted), and
  only there.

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
| v0.2.1 | 2026-12-30 | editor review fixes, full screen and maximize, hiding, icons, Verteron Display wordmark, `/browser-check`; SDK stays 0.3.0 |
| v0.2.2 | 2026-12-30 | curve and surface parametrization, engine version dialog on /projects, movable and resizable code editor window; SDK stays 0.3.0 |
| v0.3.0 | 2026-12-30 | M8 part 1: Jolt physics (rigid bodies, colliders, Create > Physics, collider outlines); SDK 0.4.0 (module ABI 5) |
| v0.4.0 | 2026-12-30 | M8 part 2: keyframe animation (`.vtanim` clips, Animator component, Animation panel); SDK 0.5.0 (module ABI 6) |
| v0.5.0 | 2026-12-30 | M8 part 3: game UI basics (UI layer renders first), keyboard and mouse input (input map, Input panel), scene physics settings, editor fixes, every window in the Window menu; SDK 0.6.0 (module ABI 7) |
| v0.6.0 | 2026-12-31 | M8 part 4, release candidate for 1.0.0: simple GPU particles (ParticleEmitter component, GPU compute simulation, soft camera-facing quads, Create > Particle emitter, demo sun flares); SDK 0.7.0 (module ABI 7) |
| v0.7.0 | 2026-12-31 | M8 part 5, release candidate for 1.0.0: game flow and prefabs for game code (Clone, FindMesh/FindMaterial, ResetScene, time scale, Visibility/MeshRenderer/Light/Spin in the SDK), editor File > Load demo, Spire sample game plan, manual verification plan; SDK 0.8.0 (module ABI 8) |
| v0.7.1 | 2026-12-31 | fix: data in bind mounts below the installation folder for Installer 0.6.1+ (no named volumes), services run as the installer's user; SDK 0.8.0 unchanged |
| v0.8.0 | 2026-12-31 | Spire improvements, editor Play input focus (Ctrl+Shift+Esc / Shift+F1 release), Import project on /projects, File > Upload files, -project/-game zip names, the server survives a lost database connection; SDK 0.8.1 (module ABI 8: `RigidBody::lockRotation`, `LightType::Ambient`) |
| v0.8.1 | 2026-12-31 | editor File > Import project (.zip) replaces the open project after a warning and a "Before import" save, Verteron Display wordmark on the site pages (TTF shipped), `?trace=loader` start-up timeline, lost GPU device reason and advice; SDK 0.8.1 unchanged |
| v0.8.2 | 2026-12-31 | editor loading screen: animated WebP logo (7.2 s intro + seamless 6.4 s loop, 1.5x, 25 fps, quality 55, alpha) that keeps playing while start-up blocks the main thread, main() starts at once, one 6.4 s idle loop period in the logo SVGs, Loader logo workflow; SDK 0.8.1 unchanged |
| v0.8.3 | 2027-01-01 | new website (look, landing blocks, Features/Docs/Download pages, user guide, experimental labels, BASE_PATH URLs); editor fixes from the v0.8.2 check: Play releases the input with Shift+Esc only (viewport hint while unlocked), blocking window during Import project, Output Log wrapping, line selection, Copy / Copy all, lost GPU device diagnostics (mode, scene size, pointer lock timing, `?rawpointer=0`), loader intro re-rendered (grid flat until the particle lands) and shown only once downloaded, Spire fixes (Escape only pauses, weaker ambient, handrail, blue target hint), releases experimental unless stable; SDK 0.8.1 unchanged |
| v0.8.4 | 2027-01-01 | fix: projects open again (the editor shell skips and ignores the website's aborted view transition); website: animated logo on the landing page, top menu highlights the current page, download page offers three SDK versions; SDK 0.8.1 unchanged |
| v0.8.5 | 2027-01-01 | Spire menu on P with a HUD hint (Escape stays the browser's, documented); lost GPU device message names the last GPU data changes, `?gpu=noparticles,nolights,noshadows,noocclusion` diagnostics; Spire logs button clicks; SDK 0.8.1 unchanged |
| v0.8.6 | 2027-01-01 | hidden game UI buttons no longer stay clicked (Spire restarted every frame); game mouse from the input events (no lost releases or fast clicks); Spire log format; website: landing page for signed-in users; SDK 0.8.1 unchanged |
| v0.8.7 | 2027-01-01 | Spire GPU test variants (File > Load demo > Spire GPU tests: no particles, no game lights, no relief, no shot effects, minimal; the HUD names the variant); SDK 0.8.1 unchanged |
| v0.8.8 | 2027-01-02 | particles in one pool with stable per-emitter slices (no new GPU buffer and particle reset per shot, the suspected cause of the DXGI_ERROR_DEVICE_HUNG hangs): only drawn emitters take room, freed ranges reused, repack before growing, shrink when mostly empty, release when unused; beacon sparks no longer restart at every shot; SDK 0.8.1 unchanged |
| v0.8.9 | 2027-01-02 | game code built by an older engine is rebuilt: server builds write `build/game.engine`, a stored module with a missing or other engine stamp is rebuilt on project open (fixed the Spire DXGI_ERROR_DEVICE_HUNG in an older project); compiler object cache keyed by the engine release, File > Force rebuild (Ctrl+Shift+B); typing in the code editor works again (EditContext); SDK 0.8.1 unchanged |
| v0.9.0 | 2027-01-02 | central sign-in with the Installer's auth module (needs Installer 1.3.0 and auth 1.3.0, deploy.json schema 3; invitation only, `installer auth invite add verteron --email ADDRESS`; `VERTERON_REGISTRATION` removed; migration `0002_central_auth.sql`; new release file `auth-theme.tar.gz`; projects of earlier accounts taken over on the Account page); Outliner drag and context menu on the whole row, entity Cut / Copy / Paste (Ctrl+X/C/V, Paste as child, one undo step, world position kept); editor loader: the animated SVG logo again; SDK 0.8.1 unchanged |
| v1.0.0 | 2027-01-02 | **first stable release**: the basic feature set is considered stable, project/scene formats and the game API kept compatible within 1.x (SemVer); since 0.9.0: sign-in pages show the finished logo without its intro, user guide checked against the current version, release-notes intro names Installer 1.3.0 + auth 1.3.0 and `auth-theme.tar.gz`; no new settings or migrations; `v1.0.0` in `deploy/stable-releases.txt`; SDK 1.0.0 (stable, `sdk-v1.0.0`; same API and module ABI 8 as 0.8.1) |
