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
4. Not a git repo with commits yet: the user creates the GitHub repo later. Do not commit unless asked;
   the tree must stay uploadable to an empty repo (`reference/` and `build/` are git-ignored).

## Conventions (from the user)

- Plans may be Hungarian; documentation, code comments, UI text, file and folder names are English.
- SOLID + design patterns; replaceable modules behind stable interfaces.
- No memory leaks, ever: every allocation has an owner that frees it; track per `MemoryTag`.
  WASM memory cannot shrink → also fight fragmentation (pools, arenas, dense ECS rows).
- GPU-first: only control runs on the CPU (exception: Jolt rigid bodies, complemented by GPU modules).
- Editor-only lazy redraw; games render every frame.
- Mermaid diagrams only.

## Milestone status

| Milestone | Status |
|---|---|
| M0 — skeleton (CMake, CI, platform, WebGPU, main loop, triangle) | done (CI not run yet: no remote repo) |
| M1 — core (memory, jobs, ECS, reflection, CommandQueue, assets OBJ/MTL, module loader prototype) | in progress |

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
- [ ] Asset GUIDs + `.meta` files, asset database across types, hot reload hook
- [ ] JSON serialization driven by reflection
- [ ] User module loader prototype (Architecture 11.4: relocatable side module, arena-bound malloc, table slots)
- [ ] Fragmentation metrics surfaced (pool `Waste()` exists; profiler view later)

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
- [x] GitHub Actions CI (native + web, warnings as errors, runtime artifact) — green on the first push (run 52151701830)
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

## Next steps

1. Browser check procedure (done once for M0): `python3 tools/serve.py build/web-release/runtime --port 8080`
   on the server; on the workstation `ssh -p 917 -l <user> -i <key> -N -L 8080:127.0.0.1:8080 <server>`
   (password login is disabled), then open http://127.0.0.1:8080/. Automate later with headless Chromium.
2. M1 remaining: user module loader prototype (risk R1, Architecture 11.4). Planned approach to evaluate:
   PIE/relocatable wasm (`-fPIC`, wasm-ld `-pie`/`--experimental-pic`) importing shared memory, table,
   `__memory_base`/`__table_base`; engine API as plain function imports; `malloc`/`free`/`operator new`
   bound to a per-module arena; per-thread instantiation with identical bases; `thread_local` forbidden.
   Compare against Emscripten `dlopen` + custom arena to see how much of libdylink can be reused.
3. M1 remaining: reflection-driven JSON serialization; asset GUIDs/.meta; fragmentation metrics view.
4. Then M2 (GPU scene, culling, Blinn-Phong, WGSL preprocessor with `#ifndef`, cone step mapping).
