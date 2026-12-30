# Verteron Engine — Work Log

Running log of completed work, so that development can be resumed in a new session.
The design is in [Architecture.md](Architecture.md) (Hungarian plan); this log is the source of truth for
*what is implemented*. Newest entries first in "Session log".

## How to resume

1. Read this file, then `docs/Architecture.md` (sections referenced below).
2. Environment (dev server, see `/root/MAINTENANCE-LOG.md`): cmake 3.22, ninja 1.10, gcc 11.4,
   Emscripten 7.0.5 in `/opt/emsdk` (`source /opt/emsdk/emsdk_env.sh` before web builds).
   No Dawn on this machine (2 cores, 3 GB RAM): native builds are GPU-less (`VT_NATIVE_GPU=OFF`).
3. Build and test:
   ```bash
   cmake --preset native-debug && cmake --build build/native-debug -j2 && ctest --preset native-debug
   source /opt/emsdk/emsdk_env.sh
   cmake --preset web-debug && cmake --build build/web-debug -j2 && ctest --preset web-debug
   ```
   Browser check (software WebGPU, no GPU/display needed): serve the runtime with `tools/serve.py`, then
   `node tools/webcheck.mjs --chrome /opt/chrome-headless-shell/linux-159.0.8154.112/chrome-headless-shell-linux64/chrome-headless-shell --url http://127.0.0.1:<port>/ --wait-for "WebGPU ready" --screenshot out.png`
   (needs `source /opt/emsdk/emsdk_env.sh` for node). Read the PNG to verify rendering.
   Sanitizers (native): `cmake --preset native-asan && cmake --build --preset native-asan && ctest --preset native-asan`.
4. Git: https://github.com/bbalazs2002/Verteron-Engine (`origin`, branch `main`). The user set up `gh` with a
   fine-grained token; pushing works. Repo-local identity: `bbalazs2002` + GitHub noreply address.
   CI (GitHub Actions): native, native-asan, web. Check a push with `gh run list` / `gh run watch`.

## Conventions (from the user)

- Plans may be Hungarian; documentation, code comments, UI text, file and folder names are English.
- SOLID + design patterns; replaceable modules behind stable interfaces.
- No memory leaks, ever: every allocation has an owner that frees it; track per `MemoryTag`.
  WASM memory cannot shrink → also fight fragmentation (pools, arenas, dense ECS rows).
- GPU-first: only control runs on the CPU (exception: Jolt rigid bodies, complemented by GPU modules).
- Editor-only lazy redraw; games render every frame.
- Mermaid diagrams only.
- Dev server resources (2 cores, 3.5 GB RAM, no GPU, shared with other services; it froze once from memory
  exhaustion): batch changes into few build/verify cycles; build with `-j1`, one build tree at a time,
  never a build and headless Chrome together; ASan and the full web render check run in CI (download the
  `runtime.png` artifact with `gh run download`); local Chrome only for debugging visuals.

## Milestone status

| Milestone | Status |
|---|---|
| M0 — skeleton (CMake, CI, platform, WebGPU, main loop, triangle) | done (verified in Chromium and Firefox) |
| M1 — core (memory, jobs, ECS, reflection, CommandQueue, assets OBJ/MTL, module loader prototype) | done |
| M2 — GPU scene and renderer | done (2026-12-28, verified by the CI render check) |
| M3 — Editor | done (2026-12-28, CI self-test) |
| M4 — Server and persistence | implemented (2026-12-28); browser-only parts need a manual check (see below) |
| M5 — Game code (SDK, hot reload, compiler service) | implemented (2026-12-28); the in-browser build flow needs a manual check (see below) |
| M6 — Export and deployment | released in v0.1.0 (player, game export, `HOSTING.md`, `vt export`, game view); next: first deployment |
| M7 — Advanced GPU: curves and surfaces (Geommod) | G1–G5 released in v0.2.0 with SDK 0.3.0 ([CurvesAndSurfaces.md](CurvesAndSurfaces.md)); review fixes released in v0.2.1; next: further 0.2.n review and fix releases |

### M7 checklist — curves and surfaces ([CurvesAndSurfaces.md](CurvesAndSurfaces.md))

- [x] G1: math core in `engine/geometry/curves/` (double): Bezier, B-spline (open, periodic), NURBS curves
      and tensor-product surfaces; basis derivatives (A2.3), rational derivatives, surface normals with a
      fallback; Bezier split, degree elevation and reduction (Forrest), knot insertion (Boehm), B-spline
      split; interpolation with averaged knots and a banded solver (open) or a cyclic solve (closed),
      Bezier and B-spline surface interpolation (fixes the Geommod version, which missed the points by up
      to 7.6 units); arc length table, closest point, control-point bounds; `.vtcurve` / `.vtsurface`.
- [x] G2: `GeometryLibrary` (CPU) and `GpuGeometry` (compute evaluation on change only: curve samples,
      surfaces straight into the mesh pool as procedural meshes), `CurveLineRenderer` (constant pixel
      width, depth-tested), `CurveRenderer` component (`visibleInGame`), `ProjectGeometry` (files under
      `assets/`, hot reload keeps ids), `AssetKind::Curve`; demo Dune surface and Orbit Track curve; the
      runtime CI compares the GPU surface with the CPU reference (max position error ~1e-6).
- [x] G3: editor — *Create > Curve* (Bezier, B-spline, exact NURBS circle, polyline) and *Create >
      Surface* (Bezier patch, B-spline patch, hill) as new `assets/curves/` / `assets/surfaces/` files;
      control polygon and points over the viewport, click and Shift+click selection, the Move gizmo moves
      the points (data points of interpolated shapes); Details section (degree, closure, samples or
      resolution, spacing, point position and weight, insert/delete point, interpolate/bake, Bezier
      elevate/reduce, split at `t` into a new asset, knot insertion, uniform knots); every edit is one
      undo step (drags merge); changed files are written on save and export; hot reload of outside edits.
      `CurveEditing` (vt_core) holds the operations; the editor self-test edits the demo track.
- [x] G4: `CurveSweep` — rotation-minimizing frames (double reflection) at equal arc lengths, the seam
      angle of closed curves spread over the length; circle (ellipse) and rectangle profiles, caps on
      open curves; built on the CPU in double (the frames are sequential) and uploaded as a procedural
      mesh (`SweepSync`, the node's `MeshRenderer` points at it, unnamed so scenes do not save it).
      `PathFollower` — constant speed by arc length, wrap or clamp, `-Z` along the curve. Demo: a rail
      along the Orbit Track with a cube riding it. Tests: no step at the seam, steps within 1%.
- [x] G5: module ABI 4 (`curveFind`, `curveLength`, `curveSample`, `curveClosest`; allowed inside
      `ParallelEach`), SDK 0.3.0 (`vt::FindCurve`, `vt::CurveLength`, `vt::CurvePoint`, `vt::CurveTangent`,
      `vt::CurveClosest`, `vt::LookRotation`, the three curve components); `vt new` writes
      `assets/curves/Path.vtcurve` and the starter `Rider` follows it (tested as a wasm fixture; the CI
      export shows it).
- [x] Release `v0.2.0` (with `sdk-v0.3.0`).
- [ ] 0.2.n: review the existing features end to end and fix what is found, before new work.
- [x] Demo mode shows the project features, disabled and with an explanation:
  - the File menu's project items (save, versions, build, import, local folder, export);
  - Content Browser > Files with a sample project (`DemoProject`);
  - a *Code Editor* panel (read-only preview with syntax colouring; in a project it points to the Monaco
    overlay);
  - an *Uploads* panel (drop zone, sample uploads; in a project the real uploads, Import, Clear finished).
  - CI screenshot `editor-demo-panels.png` (`?selftest=demo-panels`).
- [x] 0.2.1 fixes (user review, 2026-12-29):
  - no selection in Play / Pause (viewport and Outliner);
  - file manager in Content Browser > Files (`ProjectFiles`, `FileManagerView`): folder tree, path bar,
    new folder, rename, cut / copy / paste, duplicate, delete, drag onto a folder to move (Ctrl: copy),
    right-click menus, All files list;
    - the working copy in a project: changes reload assets and are mirrored to the local folder
      (`files_removed`); empty folders are saved through a `.vtkeep` file;
    - an in-memory sample project in the demo;
  - Monaco loading screen;
  - pan and dolly follow the camera speed (Shift + wheel);
  - files that are not text (`build/game.wasm`, images, models) open as a description in the Code Editor panel;
  - View > Icons (was "Light icons").
- [x] User proposals (2026-12-29):
  - full screen: the top bar's button, View > Full screen, Shift+F11 (Fullscreen API on the page;
    `platform::SetFullscreen`);
  - maximize a panel over the whole work area: Shift+Space on the focused panel, Window > Maximize, the
    button on the panel's tab (`MaximizePanelEvent`); the same again, or the window's close button,
    restores;
  - hiding (`Visibility` component): the Outliner's eye hides an entity and its children in the editor
    only (one undo step), Details > *Hidden in game* hides it in Play mode and exported games; the
    renderer (`SceneSync::SetVisibilityView`), curve draws and viewport icons respect it; lights still
    light the scene; collisions will keep using hidden entities (an invisible wall);
  - icons instead of button labels: Tabler Icons subset `VerteronIcons.ttf` (`tools/icons/build_icons.py`,
    `ICON_VT_*` in `IconsVerteron.h`) on the top bar, the viewport HUD, the Outliner, the file manager, the
    Code Editor and the Uploads panel, each with a tooltip.
- [x] Review of the above (2026-12-30): icons centred on their buttons (they slid to the bottom right);
  the maximize button sits on each panel's tab between the title and the close button (and restores on the
  maximized window's title bar), replacing the toolbar buttons; the top bar's wordmark (editor and website) uses
  Verteron Display, the logo's titling face (titles only, not running text).
- [x] Release `v0.2.1` (the SDK stays 0.3.0): the demo panels, the 0.2.1 fixes, the user proposals and
  their review above, and the website's `/browser-check` page.
- [ ] Manual browser check of the local folder (File > Open local folder, Chromium) with a native IDE: the
  feature exists since M4 (two-way mirroring, `vt build` / CMake for the IDE) but was never tried by hand.
- [x] Parametrization (CurvesAndSurfaces 12.1, 12.2; 2026-12-30): `ParameterSpacing` with uniform, chord
  length, centripetal (adjustable exponent), Foley–Nielson, arc length (iterated, stops when it would
  diverge) and manual intervals; an optional parameter domain [a, b] per curve and per surface direction;
  knots from the control polygon; resampling by arc length; per-direction spacing on surfaces; the Details
  panel edits all of it; file fields `exponent`, `intervals`, `domain` (old files read unchanged). Inheriting
  the parametrization of source curves waits for the surface-building operations (loft, Coons).
- [ ] Later (to be discussed, CurvesAndSurfaces 12.3, 12.4): experimental representations (T-splines, Newton
      form, PH curves, …); the SolidMesh closed-surface constraint.

### M1 checklist

- [x] Base types, logging (sinks), assertions, `Format`
- [x] Memory: `MemoryTracker` (per-tag stats, leak report), `IAllocator`/`HeapAllocator`, `LinearArena`
      (block merge on reset), `PoolAllocator` (page-aligned, releases empty pages), `HandlePool` (generational, stable pages)
- [x] `InplaceFunction` (no-alloc callables), `JobSystem` (workers, helping Wait, ParallelFor)
- [x] Reflection: `FieldInfo`, `VT_COMPONENT` / `VT_FIELD`, attributes (Range, Hidden, ReadOnly)
- [x] ECS: `ComponentRegistry` (POD components, concept-checked), archetypes with 16 KB SoA chunks,
      dense rows (swap-with-last), chunk pool, `Query<const A, B>` (Each, EachWithEntity, ParallelEach, Count),
      per-column change versions, `ReleaseEmptyArchetypes` + `Unregister` (module unload path)
- [x] `CommandQueue` (double-buffered, arena-allocated, thread-safe push)
- [x] OBJ/MTL importer (tinyobjloader), MTL → `MaterialDesc` (Blinn-Phong), smooth normal generation,
      closed-manifold detection (`IsClosedManifold`, prerequisite for SolidMesh)
- [x] `AssetStore<T>`: async load on workers, completion applied via CommandQueue on the main thread,
      path dedup, counted `AssetRef<T>`, release only in `CollectGarbage()` (once per frame)
- [x] `Guid` (v4, canonical text), `AssetDatabase` (GUID <-> path, `.meta` sidecars with importer + settings,
      move keeps GUID, copied `.meta` gets a new GUID, change listeners for hot reload), `IFileWriter`,
      `NativeFileWriter` (atomic write via rename), `MemoryFileSystem`
- [x] `AssetStore::Reload` (old value stays usable, swap at `ProcessCompletions`, failed reload keeps the old
      value, `Revision()`), queued reload if the source changes during a load
- [x] JSON: `JsonValue` (ordered objects), parser (RFC 8259, depth limit, line/column errors, surrogates),
      writer (shortest round-trip numbers, pretty/compact)
- [x] `FieldSerializer`: reflection-driven component JSON (`{"type","version","fields"}`), fields by name,
      tolerant reading (missing -> default, unknown/mistyped -> warning)
- [x] User module loader prototype (`engine/module/`, Architecture 11.4.1): `WasmBinary` (dylink.0, imports,
      exports), import allowlist, `ModuleHeap` (size classes + large blocks, all released on unload),
      own 64 KB shadow stack, process-wide `TableAllocator` (slot reuse), JS glue with trap reporting,
      `VtModuleHost` C ABI, static destructors via `__cxa_atexit`. Fixtures built as real side modules.
      Not yet (M5): per-thread instantiation, async compile, libc++ import set, registration checks.
- [x] Fragmentation metrics: `AllocatorStats` + `IMemoryStatsSource` + `MemoryStatsRegistry` (RAII
      registration); sources: pools, arenas, `World` (chunk pool, chunk rows), `ModuleLoader` (per module);
      `QueryProcessHeap()` (mallinfo + WebAssembly memory size). Profiler panel comes with the editor (M3).

### M2 checklist

- [x] WGSL preprocessor (`engine/shader/`): includes with namespace roots (`engine/`, `project/`), never
      leaving a root; `#define/#undef`, object-like macro expansion outside (nestable) comments; `#if/#ifdef/
      #ifndef/#elif/#else/#endif` with a full C-like expression parser (`defined`, arithmetic, bitwise,
      logical, ternary); `#pragma once`, `#pragma permutation` (first value = default, unknown value =
      warning); `#error/#warning`; circular-include detection; source map (`MapLine`); 10 tests
- [x] Headless browser verification: Chrome headless shell + SwiftShader WebGPU, `tools/webcheck.mjs`
      (DevTools protocol: console, exceptions, wait-for text, screenshot); also in CI (web job)
- [x] `RangeAllocator` (best fit, coalescing, aligned, growable; fragmentation metric),
      `DeferredReleaseQueue` (serial-tagged releases), `GpuResources` (submission serials via
      `OnSubmittedWorkDone`, explicit `Destroy()` of retired buffers/textures), `GpuBufferArena` (one big
      buffer, suballocated, grows by GPU copy, generation counter for bind-group rebuilds)
- [x] Upload path: per-frame staging ring — moved to the future options (Architecture 22): only if a
      measurement shows `queue.writeBuffer` as a bottleneck
- [x] GPU scene: `LocalTransform`/`Parent`/`MeshRenderer` components; `SceneSync` (dense slots with
      reuse, chunk-level change detection via column versions, creation/removal by stamping, hierarchy
      flattened into depth levels, parent cycles broken with a warning; 5 tests); `GpuScene` (delta upload
      in coalesced ranges, growth by re-upload from the CPU mirror, one compute dispatch per level with a
      dynamic-offset uniform); engine shader library embedded at build time (`engine/shaders/**` ->
      `engine/...`), `ShaderCompiler` maps WGSL compiler messages back to source files; runtime demo scene
      (41 nodes, 4 levels) verified by headless screenshot
- [x] Mesh pool: `PackMesh` (interleaved 32-byte vertices, one primitive per submesh, Ritter bounding
      spheres, validation), `CreateBox`/`CreateUvSphere`, `GpuMeshPool` (shared vertex/index arenas,
      primitive table, frees deferred by submission serial, content version); OBJ assets are uploaded with
      `AddMesh(MeshData)` once the asset pipeline feeds it
- [x] Compute frustum culling -> indirect draws: `DrawBatches` (one batch per primitive, instance ranges),
      `Frustum` (Gribb-Hartmann, mirrored in WGSL), `GpuDrawQueue` (reset + cull dispatches, atomic
      append into visible lists, one `DrawIndexedIndirect` per batch, batch offset via dynamic uniform so
      `indirect-first-instance` is not required; visible-count readback for statistics). CI asserts
      "culling: 21 of 22 renderables visible" (one demo object sits behind the camera)
- [x] Two-pass Hi-Z occlusion culling for the camera: `HiZPyramid` (farthest depth, level L =
      max(1, floor(size/2)), odd remainders absorbed by the last texel so pixel p lies under texel
      min(p >> L, size - 1)); the early pass draws what was visible last frame, `cull_late` tests every
      frustum survivor (bounding cube projected, level where it spans at most 4x4 texels) against the
      pyramid built from the early depth, stores the visibility for the next frame and appends the newly
      visible to a late slot drawn on top. Visibility lives after the instance lists in the `visible`
      buffer (the culling pass is at the default limit of 8 storage buffers per stage). CI: a probe hidden
      behind the pedestal is culled ("culling: 23 of 25 renderables visible")
- [x] Blinn-Phong forward shading: `IShadingModel` strategy (`SHADING_MODEL` permutation in
      `engine/shaders/shading/forward.wgsl`; a model is a WGSL file with `shade_light`/`shade_ambient`),
      `MaterialTable` (one storage buffer, per-instance material index), `Light` component + `LightSync`
      (positions/directions read from GPU world matrices, so moving lights cost no upload; max 256),
      `ForwardRenderer` (bind groups 1 = lights, 2 = materials), adjugate normal matrix, sRGB output
- [x] HDR: the forward pass renders linear radiance into an rgba16float target; `ToneMapper`
      (`post/tonemap.wgsl`: exposure, ACES fit, sRGB encoding) writes the swap chain. `SceneRenderer`
      facade owns the GPU scene, mesh pool, draw queue, shadows, cone maps, forward pass, tone mapping,
      frame uniforms and targets; the runtime demo (and later the editor viewport) only drives it
- [x] Clustered forward+: `LightClusters` assigns lights to 16x9x24 view-space clusters (exponential
      slices, up to 63 lights each; directional lights everywhere, point/spot by range sphere vs. cluster
      box) in a compute pass; the forward shader loops over its cluster's list only. Demo: eight small
      point lights around the ground
- [x] Shadow atlas: one Depth32Float atlas (4096²), quadtree buddy tile allocator, `ShadowPlanner`
      (directional = up to 4 cascades with practical split scheme, spot = one tile, directional first,
      graceful "atlas full"); light matrices computed on the GPU (`shadow_setup.wgsl`: spot perspective
      from the light node, cascades from a rotation-invariant bounding sphere of the camera frustum slice,
      texel-snapped); culling handles all views in one 2D dispatch (`args[view][batch]`); depth-only pass
      per tile (viewport + scissor); 3x3 hardware-compare PCF clamped to the tile, normal offset +
      slope bias
- [x] Point-light shadows: six atlas tiles per light (cube faces, 90 degrees plus a PCF margin, computed
      on the GPU), face chosen by the major axis of the light-to-surface direction; planner priority
      directional > spot > point. `MeshRenderer::castShadows` (NodeRender flags) keeps e.g. a light's own
      emissive mesh out of the shadow views
- [x] Relief modes (Architecture 7.6): `MaterialDesc::reliefMode` = None / LinearSearch / ConeStep
      (`relief/relief_common.wgsl`, `cone_step.wgsl`, `linear_search.wgsl`: fixed steps + binary
      refinement); `GpuMaterial` is 96 bytes. Tileable cone maps (`ConemapOptions::wrap`, CPU and WGSL;
      tested against the nearest periodic image); early exit bounded by the map's maximum height. Demo:
      wrapped brick cone map on the ground, linear-search pedestal
- [x] First uncaptured WebGPU error is shown on the page and rendering stops (no error flood)
- [x] Demo animates with a fixed step per frame, so the CI culling check is deterministic
- [x] Cone step mapping (port of the thesis): `GenerateConemap` CPU reference (tested against brute force
      and for safety), `relief/conemap_generate.wgsl` (same algorithm, conservative half-texel-diagonal),
      `ConemapLibrary` (all cone maps in one rgba16float texture array, layer per relief material, grows
      by GPU copy; readback for verification), `relief/cone_step.wgsl` (cone stepping in tangent space,
      min-of-4 cone sampling, cotangent frame from derivatives so meshes need no tangents), material
      fields `reliefLayer/reliefScale/uvScale/reliefSteps`. The runtime checks the GPU conemap against the
      CPU reference on every start (CI waits for it). Follow-ups: tileable (wrapping) cone generation,
      height maps from image assets, silhouette/self-shadowing of the relief
- [x] Demo scene in the runtime, verified by screenshot (CI artifact `runtime.png`)

### M2 follow-ups (before M3)

- [x] OBJ asset upload: `ModelUploader` (engine/gpu) takes an `ImportedModel` into the mesh pool, the
      material table and the cone map array; the result is a `GpuModel` (owned mesh/material/layer ids,
      one part per submesh). `InstantiateModel` (engine/scene, tested natively) creates a root node with
      one `MeshRenderer` child per part; instances share the GPU data; `Release` frees it.
      `ConemapLibrary::Remove` frees layers for reuse (no leak when models are unloaded)
- [x] Height maps from image assets: stb_image (pinned commit) behind `DecodeImage` /
      `DecodeHeightField` (16-bit PNGs keep their precision) and `ResampleHeightField` (bilinear, wrap or
      clamp) to the cone map layer size. MTL `disp -bm <depth> -s <u> <v> <w> map.png` sets relief depth
      and tiling (`-s` needs all three numbers: tinyobjloader takes the file name otherwise)
- [x] Debug views (`RenderDebugMode`, `FrameUniforms::debug`, 384 bytes): relief steps (heat map), relief
      height, relief cone opening, lights per cluster; the tone curve switches to Clamp. The runtime reads
      `?debug=relief-steps|relief-height|relief-cone|light-count`; the CI renders the steps and light
      count views as extra screenshots (`runtime-relief-steps.png`, `runtime-light-count.png`)
- [x] Demo: `runtime/assets` (generated by `tools/generate_demo_assets.py`: 12-sided column OBJ/MTL, studded
      16-bit tileable height map) embedded under /assets and loaded through the full asset path
- [x] CI: the warnings-as-errors flag was misspelled (`WG_` prefix from the old name) for the native
      debug and web jobs; now `VT_WARNINGS_AS_ERRORS`

### M3 checklist — Editor

- [x] Engine support: `FixedString<N>` reflected field type (`FieldType::String`, serialized, cut at code
      point boundaries), inspector attributes `Color`, `EnumNames`, `AssetRef`; components `Name`, `Spin`
      (built-in gameplay system `UpdateSpin`); `World::Revive`, `ComponentsOf`, `ForEachEntity`;
      `EntitySnapshot` (capture/restore entities with their exact component sets, same index and
      generation); `Hierarchy` helpers (world matrices, decompose, local-for-world, child lists);
      `AssetCatalog` (mesh/material names, models, prototypes); `SceneRenderer::DescribePasses`
- [x] Platform: text input and focus events, wheel in notches, keyboard capture (browser shortcuts off
      except copy/paste/cut, F5, F12), cursor shapes, clipboard (write + paste event), localStorage
      settings, URL query parameters (`PlatformServices.h`; in-memory versions for native)
- [x] Dependencies: Dear ImGui v1.93.1-docking (WebGPU backend for emdawnwebgpu, null backend for tests),
      ImGuizmo (pinned commit), behind `VT_BUILD_EDITOR`
- [x] Panel system: `IEditorPanel` + `PanelRegistry` (explicit registration), `EditorShell` (top bar with
      brand, menus, Play/Pause/Stop, undo/redo; dockspace with the default layout; status bar; global
      shortcuts; layout + open panels saved in localStorage)
- [x] Verteron theme (`EditorTheme`): full ImGuiCol mapping and style from VisualDesign, Inter/JetBrains
      Mono subsets (`tools/subset_fonts.py`), DPI scaling
- [x] Viewport: SceneRenderer into a texture, editor camera (fly, orbit, pan, dolly, focus), GPU picking
      (rg32uint id pass), selection outline and ground grid overlay, light icons, HUD pills (tools, view
      modes incl. the debug views, grid/light toggles, statistics), drop target for Content Browser items
- [x] Gizmos: ImGuizmo move/rotate/scale, world/local space, Ctrl snapping, continuous undoable edits
- [x] Outliner (tree, search, multi-select, drag-and-drop reparenting that keeps the world transform,
      inline rename, context menus), Details (reflection-driven component cards, add/remove components,
      enum/asset/colour/Euler widgets), Content Browser (models, shapes, materials), Output Log (bounded
      capture of the engine log), Compute Passes (the GPU passes of the frame)
- [x] Undo/redo: `UndoStack` (256 steps, merging of continuous edits), set/add/remove component,
      create/destroy with snapshots, reparent, duplicate (remapped parents)
- [x] Play mode: snapshot on Play, systems tick, edits not recorded, Stop restores exactly; Pause/Resume
- [x] Lazy redraw: frames only on input/events/async GPU answers/camera flight/live panels/Play; the
      viewport re-renders only on changes
- [x] Tests: engine (revive, snapshots, hierarchy, spin, fixed strings) and editor (undo, commands,
      Play/Stop, camera, the whole shell drawn headlessly with every panel, the scripted self-test)
- [x] Web editor `build/web-release/editor` with loading screen; CI runs the scripted self-test
      (`?selftest=1`, includes GPU picking) and uploads `editor.png` (artifact `verteron-editor-web`)

### M5 checklist — Game code

- [x] Module ABI 2 (`sdk/include/verteron/abi.h`): host callbacks for components, systems, queries,
      entities, keyboard; runtime component types (`ComponentRegistry::RegisterRuntime`) with field
      descriptions for the editor and the scene file.
- [x] SDK header `sdk/include/verteron/sdk.h` (header-only): math, `String<N>`, engine components,
      `VT_COMPONENT`/`VT_FIELD`, `Query`, `SystemContext`, `Registry`, `VT_GAME_MODULE`, `vt::Log`.
- [x] Engine `vt_script`: `ScriptHost` (host callbacks over the World, deferred structural changes, phases
      Start/Update/LateUpdate), `GameCode` (load, hot reload with state transfer by field name, fallback to
      the previous module, trap-safe system calls).
- [x] Import allowlist in one file, `sdk/module-imports.txt` (generated into the loader, read by the
      compiler); both libc++ ABI namespaces of `__libcpp_verbose_abort`.
- [x] Scenes keep components of game code that is not loaded (`PendingComponent`) and save them back.
- [x] Editor: `GameCodeController` (module before the scene, Play → Start/Update, keys, hot reload on
      `build/game.wasm`, stops Play and clears undo for a reload, debounced build on `src/` changes),
      File > Build game code (Ctrl+B), Build on save toggle, build/game state in the status bar, build
      diagnostics in the Output Log, starter `src/game.cpp` for new projects (`sdk/templates/game.cpp`).
- [x] App service: `BuildService` (in memory, one waiting build per project, long-poll, 10 min result),
      `POST /api/projects/:id/builds`, `GET /api/builds/:id[?state=]`, `GET /api/builds/:id/module`;
      browser `GameBuilder` writes `build/game.wasm` and emits `files_changed`.
- [x] Compiler service (`server/src/compiler`, `server/Dockerfile.compiler`, pinned emsdk + Node): source
      policy (tokens, no computed/absolute includes, no asm/EM_JS/custom imports/TLS/token pasting),
      `-nostdinc` with em++'s own include list, per-file object cache (LRU), import check with C++ names
      and hints, one job at a time, internal network only, Bearer token.
- [x] Deployment: `deploy.json` with two images and the optional `compiler` service, `compile_cache`
      volume (no backup), `COMPILER_SECRET` (generated); validated with the Installer's parser, volume and
      image checks and compose review (only the resource-limit notices).
- [x] CI: Node/Emscripten pin checks for both Dockerfiles, the real em++ compiler test in the web job, a
      `compiler-image` job (build + `deploy/compiler-smoke.sh`, which also checks that the service runs on
      the pinned Node.js); the release ships `image-compiler.tar.gz`.
- [x] CI end to end in headless Chrome (`?selftest=game-code`): a new project writes the starter code, the
      app service builds it through a locally started compiler service (real em++), the editor hot-loads
      the module, adds a `Bob` and checks in Play mode that the entity moves (screenshot
      `editor-game-code.png`: the runtime component shows in the Details panel).
- [x] SDK for local builds (`sdk-v*` release, `.github/workflows/sdk-release.yml`): the `vt` tool
      (`server/src/compiler/vt.ts`, the compiler service's pipeline bundled into `bin/vt.mjs`: `new`,
      `build`, `check`, `version`), the CMake package (`sdk/cmake`, `verteron_add_game_module`, import check
      after the link, copy to `build/game.wasm`), `sdk/module-flags.json` as the single source of the module
      flags (compiler service, vt, CMake package, test fixtures; the compiler image fills its Emscripten
      cache with `vt build`), `sdk/README.md`; `sdk/smoke.sh` in CI (new, build, cache, error location,
      source rules, CMake route).
- [x] Per-thread instantiation: `ModuleLoader` with a `JobSystem` instantiates every module on each worker
      (`JobSystem::RunOnEachWorker`; same memory/table bases, own stacks, worker tables grown and cleared),
      `ResetStacks` after a trap; ABI 3 `queryParallel` + SDK `ParallelEach`/`ParallelEachWithEntity`
      (host calls other than log/keyDown end the system; stats `ScriptHost::Parallel()`); the starter code's
      update system uses it. Web tests: 4 threads, worker participation, data/constructors not re-run,
      20 reloads with a table plateau, misuse error, repeated failures with stack reset.
- [x] Asynchronous compilation: `ModuleLoader::BeginLoad`/`Poll` (`WebAssembly.compile`),
      `GameCode::BeginLoad`/`PollLoad`/`FinishLoad`, the editor polls every frame and swaps in the module
      (stopping Play first); a newer build replaces one still compiling.

### M6 checklist

- [x] Player (`runtime/PlayerApp`): the runtime runs an exported game (`game.pak` named by the page) or,
      without one, the engine demo (fixed step, CI screenshots). Game: unpack into `/project`, read
      `project.json`, import the models (`ProjectAssets`, moved into the engine as `vt_project`), load the
      module in the background on every worker (`GameCode`), load the scene, play from its active camera,
      keyboard to the game; the page title is the game's name; errors on the page.
- [x] `Camera` component (fov, near, far, active) + `FindActiveCamera` (lowest entity index among the active
      ones, view from the world transform without scale); new and demo scenes get one;
      `RegisterSceneComponents` shared by the editor and the player.
- [x] `game.pak` (`engine/asset/GamePackage`, `server/src/export/gamePackage.ts`): flat archive with a
      validated table (safe relative paths, bounds, no duplicates, no overlap with the table); the same
      golden bytes are tested in C++ and TypeScript. `project.json` (`engine/project/GameManifest`).
- [x] Editor: File > Export game (.zip) writes the current scene into the working copy, then the bridge
      fetches the player from the app service (`/player-app/`, `VERTERON_PLAYER_DIR`, in the image under
      `/app/player`) and builds `<Game>.zip` in the browser: player, `game.pak` (scenes, assets,
      `build/game.wasm`; no sources), `HOSTING.md` (headers, nginx/Apache/Caddy/Netlify examples) and
      `serve.py` (local server with COOP/COEP).
- [x] CI: the starter code built with `vt`, exported with `server/scripts/export-sample.mjs`, served by the
      exported `serve.py` and checked in headless Chrome (`player: game running`, the game's own log line,
      screenshot `export.png`).
- [x] Game view in the editor: Play mode (and paused) renders through the scene's active camera (toolbar
      *Game camera*, on by default; gizmos and picking use its matrices, editor camera input is ignored);
      camera frustum icons in the viewport (*Icons*, pickable).
- [x] SDK 0.2.0: `vt new` writes `scenes/main.vtscene` (`sdk/templates/main.vtscene`), `vt export`
      (`--out`, `--name`, `--player`; replaces only an earlier export) with the player in the package
      (`player/`, built in the SDK release workflow), `vt::Camera` for game code (layout checked on both
      sides); CI exports with `vt` and the smoke test checks `vt export`.
- [x] Release `v0.1.0` (with `sdk-v0.2.0`).
- [ ] The first deployment through the Installer and a manual browser check of the export.
- [ ] Manual browser check: edit `src/game.cpp` in Monaco or a local folder → automatic build → hot
      reload keeps the state; build errors in the Output Log.
- Limitations (documented in Architecture 11.1/11.5): game code is freestanding C++20 plus the
  header-only part of the standard library; no thread_local in game code.

### M4 checklist — Server and persistence

- [x] Engine: `SceneSerializer` (JSON `verteron.scene` v1, reflection-driven, file-local entity ids,
      asset refs by stable catalog names through `AssetNameResolver`); `AssetCatalog` implements it.
      Platform: keys and paste go to HTML text fields (Monaco, dialogs) instead of the canvas.
- [x] Editor: `ProjectSession` (requests/events of the bridge, save list, uploads, workspace state),
      `ProjectUi` (File menu, Ctrl+S, Save version, Saves, version limit dialog, local folder dialogs,
      leave/discard prompts, status bar), Content Browser "Files", `ProjectAssets` (OBJ import from
      `/project/assets`, rename-safe remapping on reimport), `WebProjectHost` (EM_JS bridge), autosave
      timer (2 min, only when dirty and in Edit mode) and `vt_editor_autosave_now` for the hidden tab.
- [x] Server `server/`: Fastify 5 + EJS pages (landing, login, register, projects, account), email +
      password provider behind `AuthProvider`, sessions + CSRF, migrations, Postgres and in-memory
      stores (same contract tests), content-addressed blob store with proof of possession, saves
      (1 autosave, N manual, 1 system), chunked resumable uploads, quota, GC, `/healthz`.
- [x] Browser client (`server/client`, esbuild): the bridge, working copy in MEMFS, sync (missing blobs
      only), ZIP export, local folder (File System Access, IndexedDB handle, conflict choice, mirroring,
      `FileSystemObserver` or polling), Monaco overlay (C++/WGSL only, lazy), import button + dropzone.
- [x] Browser check page (2026-12-30): `/browser-check` (`views/browser-check.ejs`, bundle
      `client/browserCheck/` → `public/js/browser-check.js`), linked from the landing hero and the top bar.
      Each check is a self-contained `Check` (id, group, required/optional, `run()`), rendered by
      `view.ts`, summarized by `report.ts` (verdict + plain-text report with *Copy report*). Checks only
      what the build uses: WebGPU API / adapter (info, fallback warning) / device + a compute pipeline (the
      engine requests default limits and no features; the probe device is destroyed), WebAssembly with
      threads, bulk memory, sign extension and saturating float-to-int (validated byte probes, tested
      under Node.js), cross-origin isolation, SharedArrayBuffer, workers, Web Crypto (required); local
      storage, clipboard, Fullscreen, File System Access (optional). Not yet tried in a real browser.
- [x] Deployment target: its own subdomain (`<subdomain>`) at the root path; the optional
      `BASE_PATH` (default `/`) of the server is not used by the deployment.
- [x] Deployment: `server/Dockerfile` (built editor included), `deploy/deploy.json` (schemaVersion 2,
      validated with the Installer's parser), `deploy/docker-compose.deploy.yml` (named volume `blobs`).
- [x] CI: server job (type checks, build, tests on memory + PostgreSQL 17); the web job starts the app
      service and runs `?selftest=project-save`, then `?selftest=project-load` in a new page (edit →
      save through bridge and server → reload → restored), and builds and health-checks the image.
- [ ] Manual browser check (needs a real browser with a GPU): local folder flow, Monaco, dropzone,
      ZIP export, hidden-tab autosave. Release + first deploy belong to M6.

### M0 checklist

- [x] Repository skeleton, `.gitignore`, `.editorconfig`, `.clang-format`, CMake presets (native/web)
- [x] Pinned dependencies via FetchContent: GLM 1.0.1, tinyobjloader v2.0.0rc13, GoogleTest v1.15.2
- [x] Native build + `tests_core` (GoogleTest)
- [x] Web build of `tests_core` running under Node.js (pthreads, `GROWABLE_ARRAYBUFFERS=1`)
- [x] Platform layer: `IApplication`, own `Event` types, web adapter (html5 callbacks, rAF loop, DPR-aware
      canvas sizing), native headless adapter
- [x] `GpuContext` (emdawnwebgpu from Dawn release v20261105: async adapter/device, cancellation-safe callbacks,
      surface config/resize, explicit `Destroy()` on shutdown), `TriangleApp` (renders every frame),
      HTML shell (WebGPU + cross-origin-isolation checks, Linux flag hint), `tools/serve.py` (COOP/COEP, wasm MIME)
- [x] Runtime verified in Chromium by the user (2026-12-27): triangle visible, rotates counter-clockwise,
      vertex colors interpolate correctly (served via `tools/serve.py` + SSH tunnel)
- [x] GitHub Actions CI (native, native-asan, web; warnings as errors; runtime artifact)
- [x] README

## Session log

### 2026-12-27 — Session 1

- Design: Architecture.md 2.2 (Jolt stays for rigid bodies, GPU simulations complement it; native GPU optional).
- Installed cmake, ninja, emsdk 7.0.5 (logged in `/root/MAINTENANCE-LOG.md`).
- Created the repository skeleton and the M1 core listed above; 35 native tests pass.
- Fixed: `LinearArena` aligned offsets relative to the block instead of the absolute address.
- M0: platform layer, WebGPU context, triangle runtime, HTML shell, dev server, CI, README.
- `AssetStore<T>` with 6 tests; total 41 tests, passing natively and as WebAssembly under Node.js.
- Native debug and web release both build with `-Werror` (GLM included as SYSTEM via own `vt_glm` target,
  GLM's own library build disabled). Release `index.wasm` = 164 KB.

- Project renamed **webGraph → Verteron Engine** (2026-12-27): namespace `vt`, macros `VT_*`, CMake targets
  `vt_*`, modules `cmake/Vt*.cmake`, runtime target `verteron_runtime`, docker/db/SDK names `verteron`,
  CLI `vt`. The local folder is still `/var/dev/webGraph` (irrelevant for the GitHub repo). Both builds
  rebuilt clean with `-Werror`; 40/40 tests pass natively and under Node.js.

- Firefox bug (reported by the user): `GPUQueue.writeBuffer` threw "can't be a resizable ArrayBuffer" because
  the runtime was linked with `-sGROWABLE_ARRAYBUFFERS=2` (wasm heap exposed as a resizable buffer; Firefox's
  WebGPU rejects such views). Removed the flag from the runtime (tests under Node keep `=1`). The shell now
  catches `error` / `unhandledrejection` / `onAbort` and shows a fatal-error page with message, stack trace and
  user agent instead of a frozen canvas. Awaiting re-test in Firefox.
- GitHub repo created by the user: https://github.com/bbalazs2002/Verteron-Engine (remote `origin`).
  First commit `d566f02` pushed on top of the GitHub "Initial commit" (MIT LICENSE). Push works through
  `gh auth git-credential` (user's fine-grained token). Repo-local git identity: `bbalazs2002` with the GitHub
  noreply address (keeps the private e-mail out of public history).

- CI run 2 exposed a race in `AssetStoreTest.DeduplicatesByPath` (web job): the test pumped a fixed 1000
  iterations, a slow-starting WASM worker had not run yet, and the store's destructor then aborted on the
  unapplied completion. Fix: the completion `CommandQueue` is now owned by the store (`ProcessCompletions()`
  per frame; the destructor waits for loads and drops unapplied results, so no command can outlive it);
  the test pump is time-bounded (10 s). New test `DestroyingTheStoreDropsUnappliedResults`. Stress-tested:
  300 repeats under Node and 1000 natively, with CPU load, 0 failures.

- Firefox re-test by the user: works (triangle visible).
- M1 completed: module loader prototype, JSON + reflection serialization, GUID/.meta asset database,
  asset hot reload, fragmentation metrics, ASan/UBSan preset + CI job. 71 native tests (also clean under
  ASan/UBSan) and 77 WebAssembly tests pass.

- Visual design from the user (mockups: editor layout, website hero, CSS tokens) added under
  `docs/design/` with `VisualDesign.md`: tokens (beam = primary/selection, particle = GPU/compute, sky =
  attributes/info), typography (Inter + JetBrains Mono, embedded as subsets), editor layout, full ImGuiCol
  mapping and style values, approximations for effects ImGui lacks. Contrast ratios computed (WCAG AA).
  `web/shell.html` restyled with the tokens. Architecture: Verteron theme replaces "UE5 theme"; new default
  panels Compute Passes and WGSL Preview. The editor theme itself is implemented in M3.

- User decision: the mockups define style only; their texts are placeholders; UI language stays English.
- M2 started: WGSL preprocessor; headless Chrome (SwiftShader WebGPU) installed for automated render
  checks (libs via apt + `/opt/chrome-headless-shell`, logged in `/root/MAINTENANCE-LOG.md`).

- Found and fixed a use-after-scope in `ModuleLoader.TwoModulesAreIsolated` (host destroyed before the
  loader unloaded the module); surfaced as an OOB trap only with a different heap layout. The host
  lifetime contract is now documented on `ModuleLoader::Register`.
- `SceneSync::Sync()` advances the world version after reading (writes later in the same frame count as
  newer); change checks use `>`.

- Cone step mapping ported; the shader embedder now emits `unsigned char` arrays (non-ASCII bytes in a
  shader comment broke the build).

- Relief fix (user report: mortar looked raised): the derivative-based cotangent frame lost the sign of
  `dot(N, cross(dpdx, dpdy))`, which flips between OpenGL (y up) and WebGPU (y down) screen space, so T
  and B were negated and the relief was inverted. Brick height noise made low-frequency.
- Logos (`docs/design/logos/`, by the user) in use: favicons, landing hero title, editor mockup brand,
  runtime error page (`brand/` copied next to `index.html`); usage table in VisualDesign.md section 5;
  animated variants are reserved for loading screens.
- Shell fix: when the environment check fails (no WebGPU / no isolation) the crash of `main()` that
  follows no longer replaces the explanation.

### 2026-12-28 — Session 2

- The previous session was cut off by a system error during M2 step 3 (relief modes); all edits had
  been written, only build and verification were missing. The project folder is now
  `/var/dev/VerteronEngine` (was `/var/dev/webGraph`): the CMake build trees were recreated.
- Found while verifying: a `vec3u` in the WGSL `Material` aligned to 16 bytes (112 instead of 96), so
  every material read was shifted. Rule: no vec3 padding fields in host-shared structs; use scalars.

- M2 finished: HDR + ACES tone mapping and the `SceneRenderer` facade; point-light cube shadows and
  per-renderable shadow casting; relief modes (linear search / cone step) with tileable cone maps;
  two-pass Hi-Z occlusion culling; clustered forward+ lights. Every step verified by the CI render check.
- First run of the new resource rules: one native and one web build per batch (`-j1`), no local Chrome;
  the CI caught a storage-buffer limit error (9 > 8), fixed in the next commit, and its screenshot
  artifact replaced the local render check.
- Staging ring moved to the future options (Architecture 22). M2 follow-ups done in one batch: OBJ upload
  path, image height maps (stb_image), debug views, demo column asset.

- M3 (editor) implemented in batches: engine support and platform services, editor core and panels,
  native tests (131 pass), then the web editor with the WebGPU viewport; verified through the CI
  self-test and screenshot (no local browser, per the resource rules).
- Found by the CI editor check: (1) the browser binding validates `depthClearValue` even with a Load op
  (the C++ default is NaN), so every depth attachment sets it; (2) on the web a released WebGPU handle's
  id is reused by the next object, so caches must hold the object (`wgpu::TextureView`/`wgpu::Buffer`),
  never compare raw handles: the tone mapper kept a bind group of a destroyed HDR texture after the
  viewport resized (fixed there and in the light clusters). The self-test then passed in headless
  Chrome (25 checks, including GPU picking).

- M3 fixes after the user's review: view modes Normals, Unlit (material colours under a sky/ground
  ambient) and No materials (plain grey geometry), also as `?debug=normals|unlit|no-materials` in
  the runtime (CI screenshots); WASD/QE camera movement without holding a mouse button (World: along the
  ground and world up, Local: camera axes), tools on 1-4, Shift + wheel sets the speed, Shift + right
  drag pans; top bar text centred; the UI keeps redrawing 0.75 s after input (ImGui's time-based modal
  fade and tooltip delay stalled with frame-count-based lazy redraw); the loading screen waits for the
  logo intro (4 s). Gizmos could not be dragged: `ImGuizmo::BeginFrame()` was never called (it resets the
  hover flag, so a handle hovered once could never be grabbed) and `IsUsing`/`IsOver` were queried
  outside the gizmo's ID scope (always false). New headless tests drag the gizmo and drive the camera
  with simulated input.
- No materials is now the cheapest view (user request): no material reads, relief, lights or shadows in
  the shader, and the renderer skips the light clustering for every view that does not show lights and
  the shadow setup, shadow-view culling and shadow tiles for every view without shadows (Compute Passes
  shows them inactive). `powerPreference` is no longer passed on Windows, where Chrome ignores it and
  warns (crbug.com/369219127).

### 2026-12-28 — Session 3

- M4 implemented in one batch (engine/editor, server, client, deployment, CI). Store contract tests ran
  locally against a throwaway `postgres:17-alpine` container (tmpfs, removed afterwards), all 20 tests pass;
  the server was smoke-tested over HTTP with the built editor (headers, MIME types, injected bootstrap).
- Decisions: blobs are content-addressed, so a hash alone must never grant access (proof of possession
  via `blob_grants`); manifests are blobs too; the editor works without the bridge (standalone demo).
- User review: the deployment gets its own subdomain (`<subdomain>`, root path; no `BASE_PATH`);
  Node.js pinned exactly to the newest release, 26.15.1 (`server/.node-version`, `engines`, Dockerfile
  tag + digest, checked by CI; upgrading is a separate maintenance task). Interface size: automatic from
  the screen size (short side < 900 CSS px: 100 %, < 1200: 115 %, < 1600: 130 %, else 150 %), manual in
  Edit > Settings (75–200 %) or with Ctrl+= / Ctrl+- / Ctrl+0, saved per user (`InterfaceScale`).

### 2026-12-28 — Session 4 (M5)

- Game code end to end: ABI 2 + SDK, `ScriptHost`/`GameCode` (web tests with real modules: load, Start
  spawns, Update moves, hot reload v1 → v2 keeps state, a trap is reported, a failed reload keeps the
  previous module), editor integration, app-service builds, compiler service.
- Finding: libc++ cannot be linked into a side module (weak definitions always become imports in
  Emscripten's dynamic linking, even with `-Bsymbolic` or `--whole-archive`), so game code uses the
  header-only part of the standard library; the compiler names the offending C++ function.
- Finding: Emscripten 7 uses the libc++ ABI namespace `std::__2`.
- The Installer passes env values only through `.env.production`, so the compiler service reads the same
  file; it drops `DATABASE_URL` at start, has no database network, and its child processes get a minimal
  environment.

### 2026-12-28 — Session 5 (M5 follow-ups)

- SDK for local builds (`vt`, CMake package, `sdk-v*` release), per-thread module instantiation with
  parallel queries (ABI 3), asynchronous compilation.
- Finding: a shared-memory side module guards its data-segment initialization, so instantiating it again
  on a worker re-runs neither the data nor the constructors; only the main thread applies relocations.
- Finding: a JS exception that ends a module call can unwind engine frames too (a host function that
  refuses the call), so the call wrappers save and restore the engine's stack pointer; the module's own
  stack pointer is reset with `ModuleLoader::ResetStacks` after a failure.
- The Installer only considers SemVer tags (`v1.2.3`/`1.2.3`), so `sdk-v*` releases never show up as
  application updates; they are also never marked latest.

### Releases

- Push a tag `vX.Y.Z` (after `CMakeLists.txt` `project(VERSION)` and `server/package.json` `version` were
  set to it): `.github/workflows/release.yml` builds and tests the web editor, builds and starts the
  image, and publishes the GitHub release with the Installer assets (`deploy.json`,
  `docker-compose.deploy.yml`, `image.tar.gz`, `migrations.txt`, `SHA256SUMS`). A `-pre` suffix makes
  a pre-release.
- v0.0.1 (2026-12-28): first test release of the M0–M4 state, for trying it on the server through the
  Installer (`<subdomain>`).
- v0.0.2 (2026-12-28): M5 game code (second image `verteron-compiler`, `COMPILER_SECRET`).
- v0.0.3 (2026-12-28): module ABI 3 (`ParallelEach`, per-thread instances), background compilation,
  slim images (compiler image toolchain subset).
- v0.1.0 (2026-12-29): M6 export (player, `game.pak`, *Export game*, `HOSTING.md`, game view), with
  SDK 0.2.0 (`vt export`).
- v0.2.0 (2026-12-29): M7 curves and surfaces (G1–G5: NURBS core, GPU evaluation, editing, sweeps,
  path following), with SDK 0.3.0 (module ABI 4 curve queries). 0.2.n fix releases follow.
- v0.2.1 (2026-12-30): editor review fixes (demo mode shows the project features, file manager, no
  selection in Play, Monaco loading screen), full screen and maximize a panel, hiding (`Visibility`), Tabler
  icons, the Verteron Display wordmark, the website's `/browser-check` page; the SDK stays 0.3.0.
- SDK: push a tag `sdk-vX.Y.Z` (= `sdk/VERSION` = the `VT_SDK_VERSION_*` macros in `sdk.h`);
  `.github/workflows/sdk-release.yml` packages, smoke-tests and publishes `verteron-sdk-X.Y.Z.tar.gz`/`.zip`.

## Next steps

1. Browser check procedure: `python3 tools/serve.py build/web-release/runtime --port 8080` on the server; on
   the workstation `ssh -p 917 -l <user> -i <key> -N -L 8080:127.0.0.1:8080 <server>` (password login is
   disabled), then open http://127.0.0.1:8080/. Automate later with headless Chromium.
2. M4 and M5 manual browser checks (see the checklists), then M6 — export and runtime packaging.
3. Editor follow-ups: Profiler/WGSL Preview panels; dropzone target areas drawn by ImGui (today an HTML
   overlay; the Uploads panel only shows the hint); upload pause/cancel in the Uploads panel.
