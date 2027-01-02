# Verteron Engine — Architektúra

> Állapot: **2027-01-02**, v1.0.0 után. A fejezetek elején az **Állapot** sor mondja meg, mi készült el és mi
> terv még; a részletes haladás és a nyitott tételek a [WORKLOG.md](WORKLOG.md)-ben vannak.
> Referencia: `reference/ConeStepMapping_thesis` (*thesis*), `reference/Geommod_Beadendo_2` (*Geommod*).
> Nyelv: ez a terv magyar; a dokumentáció, a kódkommentek, a felület szövegei, a mappák és a fájlok nevei
> angolok. Diagramok: Mermaid. Arculat: [design/VisualDesign.md](design/VisualDesign.md).
> A fejezetszámokra a kódkommentek hivatkoznak (`Architecture 11.4`), ezért a számozás stabil.

## Tartalom

1. [Célok és alapelvek](#1-célok-és-alapelvek)
2. [Tervezési elvek és minták](#2-tervezési-elvek-és-minták)
3. [Rendszeráttekintés](#3-rendszeráttekintés)
4. [Kódbázis, build célok, SDK](#4-kódbázis-build-célok-sdk)
5. [Motor mag](#5-motor-mag)
6. [GPU-n futó rendszerek](#6-gpu-n-futó-rendszerek)
7. [Renderer](#7-renderer)
8. [Geometria: görbék, felületek, SolidMesh](#8-geometria-görbék-felületek-solidmesh)
9. [Shader rendszer](#9-shader-rendszer)
10. [Játék UI rendszer](#10-játék-ui-rendszer)
11. [Felhasználói C++ játékkód](#11-felhasználói-c-játékkód)
12. [Szerkesztő](#12-szerkesztő)
13. [Szerver: app szolgáltatás és perzisztencia](#13-szerver-app-szolgáltatás-és-perzisztencia)
14. [Szerver: fordító szolgáltatás](#14-szerver-fordító-szolgáltatás)
15. [Biztonság](#15-biztonság)
16. [Verziókezelés és kompatibilitás](#16-verziókezelés-és-kompatibilitás)
17. [Build, CI, kiadás, telepítés](#17-build-ci-kiadás-telepítés)
18. [Játékexport és saját hosztolás](#18-játékexport-és-saját-hosztolás)
19. [Tesztelés](#19-tesztelés)
20. [Ütemterv](#20-ütemterv)
21. [Nyitott kérdések és kockázatok](#21-nyitott-kérdések-és-kockázatok)
22. [Fejlesztési lehetőségek](#22-fejlesztési-lehetőségek)
23. [Megfeleltetés a thesis architektúrájával](#23-megfeleltetés-a-thesis-architektúrájával)

---

## 1. Célok és alapelvek

**Célok**
- Webes 2D és 3D játékmotor és szerkesztő; a játéklogika **C++** (WASM), a shaderek **WGSL** (WebGPU).
- **A teljesítmény az első szempont**; ahol a kompatibilitással ütközik, új főverzió jelzi a törést.
- **Korszerű, akár kísérleti technikák:** GPU-vezérelt rajzolás, compute-alapú culling, cone step mapping,
  NURBS a GPU-n; tervben CBT-tesszeláció és SolidMesh.
- **Kliensoldali működés:** a böngészőben fut a renderelés, a szimuláció, az importálás és a szerkesztés; a
  szerveren csak a perzisztencia és a C++ fordítás.
- A motor **a szerkesztőtől függetlenül is használható** (SDK a GitHub release-ekben, `vt` parancssori eszköz).
- Kód a **natív IDE-ben** (File System Access API) vagy a beépített, minimalista Monacóban.
- Bővíthető, dokkolható ImGui-szerkesztő saját Verteron arculattal.
- Telepítés az Installerrel, a közös Postgres konténerrel.

**Nem célok (egyelőre):** hang (az 1.0 után, M10), mobil böngészők, node-alapú szerkesztő, WebGL2 tartalék, teljes Firefox- és
Safari-támogatás, hálózati többjátékos mód, a kész játékok hosztolása ([22. fejezet](#22-fejlesztési-lehetőségek)).

| Elv | Jelentés |
|---|---|
| **GPU-first** | A CPU vezérel (bemenet, játéklogika, ütemezés, parancsrögzítés); a tömeges számítás a GPU-n fut. Kivétel: a merevtest-fizika (Jolt, tervben). |
| **Adatorientáltság** | A forró kód adatai tömbökben (ECS chunkok, GPU storage bufferek). |
| **Nincs szivárgás, végtelen futás** | Minden memóriát a saját kódunk szabadít fel, a GC-re és az oldal-újratöltésre nem számítunk ([5.2](#52-memóriakezelés-és-a-végtelen-futás-szabályai)). |
| **Explicit állapotváltozás** | Módosítás a parancssoron át, meghatározott ponton. |
| **Aszinkron mindenhol** | Nincs blokkoló I/O; a GPU-visszaolvasás is aszinkron. |
| **Stabil homlokzatok** | SDK, hitelesítés, tárolás, árnyalási modell: stabil interfész, cserélhető implementáció. |
| **Lusta munka csak a szerkesztőben** | A szerkesztő kihagyja a változatlan képkockákat; a kész játék soha. |

---

## 2. Tervezési elvek és minták

A teljes projektre a **SOLID** érvényes:
- **S:** egy osztály egy felelősség. Például a `SceneRenderer` homlokzat mögött külön osztályok vannak:
  `GpuScene`, `GpuDrawQueue`, `ForwardRenderer`, `ShadowRenderer`, `ToneMapper`.
- **O:** bővítés regisztrációval. Ilyenek a panelek (`PanelRegistry`), a komponensek
  (`ComponentRegistry`) és az árnyalási modellek (`IShadingModel`).
- **L:** az interfész mögötti implementációk ugyanazokon a szerződésteszteken futnak. Például a szerver
  memória- és Postgres-tárolója közös tesztcsomagot használ.
- **I:** kicsi, célzott interfészek, például `ICommandQueue`, `ISurfaceMeshes`, `IFileWriter`.
- **D:** konstruktoros függőséginjektálás. A panelek csak az `EditorContext` homlokzatot látják.

| Minta | Hol |
|---|---|
| Homlokzat | `vt::` SDK, `SceneRenderer`, `EditorContext` |
| Pehelysúly | megosztott meshek, anyagok, kúptérképek; a példány csak handle-t és transzformációt tárol |
| Parancs | `CommandQueue` (késleltetett módosítás), `IUndoableCommand` (visszavonás, összevonás) |
| Stratégia | árnyalási modell, hitelesítés, tároló (memória / Postgres), fájlfigyelés (`FileSystemObserver` / polling) |
| Megfigyelő | szerkesztőesemények (`EditorEvents`), asset-újratöltés, hídesemények |
| Regisztráció | `PanelRegistry`, `ComponentRegistry`, `MemoryStatsRegistry` |
| Objektumkészlet, handle | `PoolAllocator`, `HandlePool` (generációs handle-ök), chunk-pool |
| Repository | szerveroldali adatelérés (`server/src/repositories`) |
| Látogató | reflexió-alapú bejárás: szerializálás, Details panel |

---

## 3. Rendszeráttekintés

```mermaid
flowchart LR
    subgraph Dev["Developer machine"]
        IDE["Native IDE"]
        WS[("Local folder")]
        subgraph Browser["Chromium"]
            ED["Editor (WASM + ImGui)"]
            MON["Monaco (lazy)"]
        end
    end
    subgraph GH["GitHub Releases"]
        SDK[("verteron-sdk-X.Y.Z")]
        IMGS[("Installer assets + images")]
    end
    subgraph Server["Server (Docker)"]
        APACHE["Apache :443"]
        APP["app: Node.js + TS + EJS"]
        COMP["compiler (optional)"]
        PG[("shared Postgres")]
        VOL[("blobs volume")]
    end
    IDE <--> WS
    WS <-- "File System Access API" --> ED
    ED --- MON
    ED <-- "HTTPS" --> APACHE --> APP
    APP <--> PG
    APP <--> VOL
    APP -- "internal network" --> COMP
    SDK -. "offline builds" .-> Dev
    IMGS -. "Installer" .-> Server
```

| Komponens | Felelősség |
|---|---|
| Szerkesztő (böngésző) | renderelés, szimuláció, szerkesztés, importálás, feltöltés, munkamappa, autosave, hot reload, játékexport |
| `app` | weboldalak és a szerkesztő kiszolgálása, hitelesítés, projektek, mentések, blobok, buildek, `/healthz` |
| `compiler` | felhasználói C++ fordítása WASM-modullá, homokozóban ([11.3](#113-fordítási-folyamat)) |
| Postgres | felhasználók, munkamenetek, projektek, mentések |
| GitHub Releases | `vX.Y.Z`: Installer-assetek; `sdk-vX.Y.Z`: SDK |

---

## 4. Kódbázis, build célok, SDK

### 4.1 Repó szerkezet

```
engine/      core/ (memory, containers, jobs, json, reflection, command), platform/ (web, headless),
             ecs/, gpu/ (WebGPU layer and renderers), render/ (CPU side of rendering), shader/ (WGSL
             preprocessor), shaders/ (engine WGSL library), asset/, serialization/, scene/, geometry/
             (meshes; curves/ = NURBS core), project/ (project assets and geometry), module/ (own module
             loader), script/ (game code host)
editor/      app/ (web app, viewport, bridge), core/ (shell, context, undo, theme, geometry editing,
             project session), panels/, assets/ (fonts, brand)
runtime/     player (exported games) and the engine demo
sdk/         public headers (include/verteron/), CMake package, templates, module flags and imports
server/      src/ (app service, compiler service, vt), client/ (browser code), views/ (EJS), public/,
             migrations/, scripts/, test/
web/         HTML shells of the runtime and the editor
tests/       GoogleTest suites (tests_core, tests_editor), module fixtures
tools/       serve.py, webcheck.mjs, font and icon subsetting, demo assets
deploy/      deploy.json, docker-compose.deploy.yml, release notes
toolchain/   pinned Emscripten version
docs/        this plan, WORKLOG, design/
```

### 4.2 Build célok

| Cél | Tartalom |
|---|---|
| `vt_core` | GPU-független motor: core, ECS, asset, szerializálás, jelenet, geometria (natív és WASM) |
| `vt_platform` | web (`html5.h`) vagy natív headless adapter |
| `vt_gpu`, `vt_project` | WebGPU-réteg és renderelők; projekt-assetek (csak WASM, vagy natívan `VT_NATIVE_GPU=ON`) |
| `vt_module`, `vt_script` | saját modulbetöltő; játékkód-host és hot reload |
| `vt_editor_core`, `verteron_editor` | szerkesztő (a mag natív tesztekkel is fut; az alkalmazás csak WASM) |
| `vt_demo`, `verteron_runtime` | demójelenet; lejátszó |
| `tests_core`, `tests_editor` | tesztek (natív és Node.js alatt WASM-ként) |

### 4.3 Fejlesztői környezet

- A fejlesztőszerveren (2 mag, kb. 3,5 GB RAM, nincs GPU) a natív build GPU nélküli (`VT_NATIVE_GPU=OFF`):
  a mag, a szerkesztő magja és a tesztek fordulnak. Fordítás `-j1`-gyel.
- A WebGPU-kód a WASM buildben (`emcmake`, rögzített Emscripten: `toolchain/emsdk-version`) fordul; a
  böngészős ellenőrzés a CI-ban fut (headless Chrome, szoftveres WebGPU, képernyőképek).

### 4.4 SDK kiadás

Két release-sorozat: `vX.Y.Z` (Installer-assetek) és `sdk-vX.Y.Z` (`verteron-sdk-X.Y.Z.tar.gz` / `.zip` +
`SHA256SUMS`). Az Installer csak a SemVer tageket nézi, így a két sorozat nem zavarja egymást. Az SDK
verziója (`sdk/VERSION`) független a motorétól; a csomag tartalma:

```
bin/vt, bin/vt.mjs     vt new | build | check | export | version
include/verteron/      sdk.h, abi.h
cmake/                 find_package(VerteronSDK), verteron_add_game_module()
templates/             starter game, scene, assets, CMakeLists.txt
player/                the player for vt export
module-flags.json, module-imports.txt, emsdk-version
```

---

## 5. Motor mag

### 5.1 Platform réteg és fő ciklus

**Állapot:** kész (web; natívan headless adapter a tesztekhez).

A ciklust a `requestAnimationFrame` hajtja. A játék minden képkockában teljes munkát végez; a kihagyás csak
a szerkesztő képessége ([12.6](#126-renderelés-ritkítása-csak-a-szerkesztőben)).

```mermaid
sequenceDiagram
    participant B as Browser (rAF)
    participant CPU as CPU: control
    participant Q as CommandQueue
    participant G as GPU
    B->>CPU: Frame(t)
    CPU->>CPU: input, completed async readbacks
    CPU->>Q: Execute() (deferred mutations)
    CPU->>CPU: game systems (control only)
    CPU->>G: upload deltas
    CPU->>G: record: transforms, culling, shadows, forward, tone mapping, overlays
    CPU->>G: Queue.Submit
    G-->>CPU: async readbacks 1–2 frames later
```

**Böngészőfüggő kerülőutak** (ha a böngésző viselkedése változik, az utolsó oszlop szerint visszaállítandó):

| Kerülőút | Ok | Hol | Visszaállítás |
|---|---|---|---|
| Windowson nem küldünk `powerPreference`-t | A Chrome ott figyelmen kívül hagyja és figyelmeztet ([crbug.com/369219127](https://crbug.com/369219127)) | `engine/gpu/GpuContext.cpp`: `PowerPreferenceIgnored()` | A feltétel és a `vt_gpu_is_windows` EM_JS törlése |
| A runtime és a szerkesztő `GROWABLE_ARRAYBUFFERS` nélkül linkel (a Node-os tesztek használják) | A Firefox WebGPU-ja elutasítja az átméretezhető ArrayBuffer nézeteit | `runtime/`, `editor/CMakeLists.txt` | Ha a Firefox elfogadja, visszakapcsolható |
| Minden mélységcsatolmány kap `depthClearValue`-t, `Load` esetén is | A JS-kötés a NaN alapértéket elutasítja | minden render pass | Nem kell (ártalmatlan) |
| A bind group-gyorsítótárak a forrásobjektumot tartják meg, nem nyers handle-t hasonlítanak | Weben a felszabadított handle azonosítóját a következő objektum megkaphatja | `ToneMapper`, `LightClusters` | Szabály, marad |

### 5.2 Memóriakezelés és a végtelen futás szabályai

**Állapot:** a szabályok és az eszközök (arénák, poolok, követés, mérőszámok) készek; a Profiler panel és a
tartós (soak) tesztek tervben.

Minden erőforrásnak egy tulajdonosa van, és az szabadítja fel: CPU-memória, GPU-erőforrás, JS-objektum,
szerveroldali tárhely.

| Erőforrás | Megoldás |
|---|---|
| Ideiglenes CPU-memória | `LinearArena` (képkocka, szint), a ciklus végén egyben törlődik |
| Motorobjektumok | `PoolAllocator`, `HandlePool` (generációs handle-ök), RAII |
| Felhasználói modul | saját `ModuleHeap`, a kirakáskor egyben felszabadul ([11.4](#114-saját-modulbetöltő-szivárgásmentes-hot-reload)) |
| GPU-erőforrások | explicit `Destroy()` a `DeferredReleaseQueue`-n, a `OnSubmittedWorkDone` jelzése után; nem a GC-re bízva |
| JS-objektumok | `dispose()`, leiratkozás, `URL.revokeObjectURL` a tulajdonos `Dispose()`-ában |
| Szerveroldali tárhely | blob-szemétgyűjtés, lejárt feltöltések törlése, fordítási gyorsítótár LRU-val |

A WebAssembly lineáris memóriája **nem zsugorodik**, ezért a cél a plató: hosszú futás alatt állandó szint.
Eszközök: `MemoryTracker` címkénként (szivárgásjelentés kirakáskor és leálláskor), natívan ASan + LSan a CI-ban.

#### 5.2.1 Töredezettség kezelése

| Terület | Megoldás |
|---|---|
| Rövid élettartamú foglalások | arénák (egyben törlődnek) |
| Kis, gyakori objektumok | méretosztályos poolok, az üres lapok felszabadulnak |
| ECS | 16 KB-os chunkok egy chunk-poolból, sűrű sorok (törléskor az utolsó a helyére kerül) |
| GPU-bufferek | `GpuBufferArena`: egy nagy buffer, `RangeAllocator` (best fit, összevonás), növekedés GPU-másolással, generációszámláló a bind groupokhoz |
| GPU-textúrák | textúratömbök azonos rétegmérettel (kúptérképek), felszabadult rétegek újrahasznosítása |

Mérőszámok: `AllocatorStats` / `MemoryStatsRegistry` (foglalt és használt bájt, legnagyobb szabad blokk,
töredezettségi arány). Tervben: a félig üres chunkok és a GPU-bufferek háttérbeli tömörítése, ha a mérés
indokolja.

### 5.3 ECS és a GPU-n tárolt jelenet

**Állapot:** kész.

Saját, archetípus-alapú ECS (SoA chunkok, `Query<const A, B>`: `Each`, `ParallelEach`), oszloponkénti
változásverziókkal. A `SceneSync` ebből gyűjti a változott sorokat, a `GpuScene` összevont tartományokban
tölti fel őket.

| Adat | Mérvadó oldal |
|---|---|
| Játékállapot, `LocalTransform`, anyag, mesh, fény | CPU; változáskor delta-feltöltés |
| Világmátrix, láthatóság | GPU (szintenkénti compute-propagálás), nem jut vissza |

A felhasználói komponensek triviálisan másolhatók, standard elrendezésűek, mutató nélküliek (helyettük
handle). Így a motorban soha nem marad hivatkozás a modul kódjára vagy adatára, ami a szivárgásmentes
kirakás feltétele.

### 5.4 Job system

`JobSystem`: workerek (pthreads, COOP/COEP kell hozzá), segítő `Wait`, `ParallelFor`, `RunOnEachWorker`. A
WebGPU-parancsok a fő szálon mennek.

### 5.5 Reflexió és szerializálás

`VT_COMPONENT` / `VT_FIELD` leírók (név, típus, attribútumok: `Range`, `Hidden`, `ReadOnly`, `Color`,
`EnumNames`, `AssetRef`, verzió). Erre épül a Details panel, a JSON jelenetfájl (`verteron.scene` v1,
`SceneSerializer`; tűrő olvasás; a jelenetszintű beállítások, pl. a fizika, saját kulcson az entitások mellett), a hot reload állapotátvitele és a jövőbeli migráció. Az export is ezeket a
JSON fájlokat csomagolja (`game.pak`, [18](#18-játékexport-és-saját-hosztolás)); bináris formátum nincs.

### 5.6 Asset rendszer

`AssetStore<T>` (aszinkron betöltés workeren, a fő szálon alkalmazva, hivatkozásszámlálás, újratöltés
cserével), `AssetDatabase` (GUID ↔ útvonal, `.meta` fájlok), `AssetCatalog` (stabil nevek a jelenet
hivatkozásaihoz), `ProjectAssets` / `ProjectGeometry` (a projekt `assets/` mappája, hot reload).

| Forrás | Futásidejű forma | Állapot |
|---|---|---|
| OBJ + MTL (alapértelmezett) | indexelt háló + Blinn-Phong anyag (`MaterialDesc`), zártság-ellenőrzés | kész |
| PNG, JPG (stb_image) | magasságtérkép → kúptérkép-réteg (MTL `disp`) | kész |
| `.vtcurve`, `.vtsurface` | görbe és felület ([8](#8-geometria-görbék-felületek-solidmesh)) | kész |
| `.vtanim` | animációs klip ([5.8](#58-kulcskockás-animáció)) | kész |
| glTF 2.0, színtextúrák (KTX2 / Basis) | | tervben |

MTL → anyag: `Ka`, `Kd`/`map_Kd`, `Ks`, `Ns`, `d`/`Tr`, `Ke`; `disp -bm <mélység> -s <u> <v> <w>` →
domborzat (cone step vagy linear search).

### 5.7 Parancssor és visszavonás

A thesis `CommandQueue` / `ICommand` mintája aréna-foglalással (dupla puffer, szálbiztos `Push`); a
szerkesztőben `IUndoableCommand` (`Undo`, `MergeWith`) és `UndoStack` (256 lépés).

### 5.8 Kulcskockás animáció

**Állapot:** kész (M8). Csontváz-animáció (skinning) a glTF-fel együtt később.

- **Klip** (`engine/animation`): `AnimationClip` = hossz + sávok. Egy sáv egy reflektált komponensmezőt
  animál: cél (a gyerekek `Name`-útvonala az animált entitástól, pl. `Arm/Hand`; üres = maga az entitás),
  komponens és mező neve, interpoláció (step, lineáris, sima = köbös Hermite Catmull–Rom érintőkkel),
  kulcsonként 1–4 float. Animálható: `f32`, `vec2–4`, `quat` (a rövidebb íven, normalizálva), valamint
  `bool`, `i32`, `u32` (mindig lépcsős). Így bármely motor- vagy játékkomponens mezője animálható, a
  reflexión keresztül.
- **Asset:** `.vtanim` JSON (`verteron.animation`, 1. verzió, kulcs = `[idő, érték...]`), az `assets/` alatt;
  a `ProjectAnimations` tölti be az `AnimationLibrary`-be és nevezi el a katalógusban (mint a görbéket).
- **`Animator` komponens:** klip, ismétlés (Once, Loop, Ping pong), idő, sebesség, lejátszás. Az `Animator`
  rendszer a játékban (Play mód, lejátszó) a játékkód után és a fizika előtt fut: lépteti az időt és
  beírja a mintavételezett értékeket (a kinematikus testek így követik az animációt). A megállított
  Animator tartja a pózát; a játékkód az `Animator` mezőivel indít, állít meg és tekeres
  (SDK 0.5.0, ABI 6: `vt::Animator`, `vt::FindAnimation`, `vt::AnimationDuration`).
- **Szerkesztő:** *Animation* panel a kijelölt entitás (vagy legközelebbi őse) Animatorához: *Animate*
  (Animator és új klip), hossz, előnézeti idő (húzásra Edit módban beírja az értékeket a jelenetbe),
  *Key transform* és *Key field* (kulcs az aktuális értékből az előnézeti időben), sávok interpolációval,
  kulcsok egy kis idővonalon (kattintás = ugrás), kulcs és sáv törlése. A klipszerkesztés visszavonható;
  a fájlok a projekt mentésekor íródnak ki.

---

## 6. GPU-n futó rendszerek

### 6.1 Áttekintés

```mermaid
flowchart LR
    UP["Delta upload"] --> TR["Transform propagation<br/>(compute, per level)"]
    TR --> CULL["Culling: frustum + two-pass Hi-Z"]
    CULL --> DRAW["Indirect draws"]
    TR --> LIGHT["Light clustering"] --> DRAW
    GEO["Curve / surface evaluation<br/>(on change)"] --> DRAW
```

### 6.2 Transzformációk és culling

**Állapot:** kész.
- Transzformáció-propagálás: hierarchiaszintenként egy compute dispatch (`GpuScene`).
- Culling: frustum (Gribb–Hartmann) és kétlépéses Hi-Z occlusion (`HiZPyramid`, az előző képkocka
  láthatósága); a kimenet közvetlenül az indirect argumentumbuffer (`GpuDrawQueue`, batch-enként egy
  `DrawIndexedIndirect`). Az árnyéknézetek egy 2D dispatch-ben cullolnak.

### 6.3 Adaptív tesszeláció: Concurrent Binary Tree (CBT)

**Állapot:** tervben (M10), előtte megbeszélés. A WebGPU-ban nincs hardveres tesszeláció, ezért compute-alapú:
**CBT** (Dupuy 2020; tetszőleges hálózatra Benyoub és Dupuy 2024). Felhasználás: terep, görbült felületek
(a felületek `ISurfaceTessellator` mögött, [8.4](#84-gpu-folyamat)), távoli objektumok. A SolidMesh nem tárol
éleket, ezért a CBT-hez GPU-n származtatott szomszédsági buffer kell.

Megbeszélendő: a két tesszelációs shaderfokozat (tessellation control / hull és tessellation evaluation /
domain) modellezése compute-ban, mivel a WebGPU nem támogatja őket: egységes felület a CBT és más
tesszelációs eljárások fölött.

### 6.4 Fizika

**Állapot:** merevtestek kész (M8 első része); a GPU-modulok az M9-ben. Merevtestek: **Jolt** v5.7.0
(CPU; tudatos kivétel a GPU-first alól, mert kevés, elágazó logikájú testre a CPU hatékonyabb).
- `vt_physics`: `PhysicsScene` az `IPhysicsWorld` homlokzat mögött (a Jolt típusai nem látszanak ki); a
  komponensek (`RigidBody`: statikus / kinematikus / dinamikus, tömeg, súrlódás, rugalmasság, csillapítás,
  gravitációs szorzó, folytonos ütközésvizsgálat, alvás, forgászár — a Jolt szabadsági fokai közül csak az
  eltolások maradnak, így a karakter kapszulája nem dől el, és a kódnak nem kell a forgatását visszaírnia, ami
  minden képkockában teleportálná; `Collider`: doboz, gömb, kapszula, eltolás, trigger) a
  `vt_core`-ban, így a szerkesztő Jolt nélkül is ismeri őket.
- Életciklus: a játék indulásakor jön létre (szerkesztő: Play, lejátszó: indulás), Stopkor megszűnik. Minden
  frissítés: szinkron az ECS-sel (új, törölt, módosult beállítású vagy átméretezett test újraépül; kívülről
  mozgatott csomópont teleportálja a testét; a kinematikus test a csomópontját követi), fix 60 Hz-es lépés
  (legfeljebb 4 lépés frissítésenként), majd a mozgó dinamikus testek pózának visszaírása a `LocalTransform`-ba
  (szülő alatt is). A test a világskálát létrehozáskor veszi át.
- Lekérdezések: `Raycast` (a triggereket átlépi; szinkron, a CPU-s Joltnál nincs szükség aszinkronra),
  kontaktesemények (kezdet, vég) az utolsó frissítésből, erő, forgatónyomaték, impulzus, sebesség, gravitáció.
- Játékkód (module ABI 5, SDK 0.4.0): `vt::RigidBody`, `vt::Collider`, `vt::Raycast`, `vt::AddForce`,
  `vt::AddTorque`, `vt::AddImpulse`, `vt::SetVelocity`, `vt::SetAngularVelocity`, `vt::Velocity`,
  `vt::AngularVelocity`, `vt::Gravity` / `vt::SetGravity`, `vt::ForEachContact`. A szimuláció a játékkód
  rendszerei után lép, és már a `Start` fázis előtt létezik; `ParallelEach`-ből nem hívható.
- A Jolt egyszálú job systemje a hívó szálon fut; a többszálú illesztés a motor job systeméhez később.
- Szerkesztő: *Create > Physics* (Ground, Box, Ball), az ütközőformák körvonala a viewportban.
- **Jelenetszintű fizikai beállítások** (`ScenePhysics`, a jelenetfájl opcionális `"physics"` kulcsa; a régi
  fájlok az alapértékeket kapják): gravitáció (irány és erősség, alapból lefelé 9,81 m/s²) és **globális erők**
  listája (név, mód, irány, erősség, be/ki). Mód: *Acceleration* (minden testet egyformán gyorsít, mint a
  gravitáció) vagy *Force* (newtonban, a könnyebb test jobban mozdul). A globális erők minden lépésben minden
  dinamikus testre hatnak (a Jolt lépésenként törli az erőket; a tolt test ébren marad); a test gravitációs
  szorzója csak a gravitációt skálázza. Szerkesztő: **Physics panel** (*Window > Physics*): gravitáció,
  *+ Add global force*; visszavonható, Play alatt az élő játékra hat, Stop visszaállítja. A további
  jelenetszintű fizikai beállítások is ide kerülnek. A játékkód `vt::SetGravity`-je felülírja a gravitációt.
- Kiegészítő GPU-modulok `IGpuSimulation` mögött (M9): részecskék, ruha, puha testek, tömeges szimulációk
  (XPBD vagy AVBD), kétirányú csatolással a Jolthoz.

### 6.5 Egyéb GPU-rendszerek

Kész: fényklaszterezés, mélységpiramis, kúptérkép-generálás, görbe- és felületkiértékelés, egyszerű
részecskék. Tervben: skinning; a fejlett, Jolttal csatolt szimulációk az M9-ben (6.4).

**Egyszerű GPU-részecskék** (M8; `scene/Particles`, `gpu/ParticleRenderer`, `shaders/particles/`):

- **Komponens:** `ParticleEmitter` (ráta/s, egyszeri `burst`, `maxParticles` ≤ 65536, élettartam- és
  sebességtartomány, kúp a csomópont +Y tengelye körül, kibocsátó gömb sugara, világtérbeli gyorsulás,
  közegellenállás, kezdő/záró méret és szín, additív vagy alfa keverés, `emitting`). A részecskék világtérben
  élnek; a legújabb a legrégebbit írja felül (gyűrű).
- **CPU** (`ParticleSync`): kibocsátónként csak azt dönti el, hány részecske születik a képkockában (a
  törtrész átvitelével) és hol (gyűrűkurzor); a `burst`-öt elfogyasztja (nullázza).
- **GPU:** egy közös részecske-tárpuffer, kibocsátónként egy szelet; a paraméterek 256 bájtos uniform
  helyeken (dinamikus offset). Szimuláció az első compute menetben (kibocsátónként egy dispatch, részecskénként
  egy szál: születés PCG-hash véletlenekkel a képkockán belül szétszórva, majd gyorsulás, közegellenállás,
  mozgás); rajzolás a forward után, a görbevonalak előtt a HDR képbe: részecskénként kamera felé forduló
  négyzet, puha korong, premultiplikált szín, mélységteszttel, írás nélkül. A részecskék egy közös poolban
  vannak; az elhelyezést a CPU-n a `render/ParticleSlices` dönti el: szeletet csak a rajzolt kibocsátó kap (egy
  rejtett sablon vagy egy később megjelenő kibocsátó addig nem foglal helyet), és megtartja, amíg rajzolódik; új
  (vagy átméretezett) kibocsátó a legjobban illeszkedő szabad tartományt kapja (a felszabadultak összeolvadnak),
  amelyet az első dispatch kiürít (`ids.z`, friss szelet). Ha nincs elég nagy szabad tartomány, az élő szeletek
  egymás mellé tömörülnek, és a pool csak akkor nő, ha így sem férnek el; ha a szeletek legfeljebb a negyedét
  használják, kisebb poolba tömörülnek (legalább 4096 részecske). Tömörítéskor a renderelő új puffert kér, és
  a szeleteket átmásolja; kibocsátó nélkül ~600 képkocka után a poolt elengedi. Így a jövő-menő kibocsátók
  (egy lövés torkolattüze) nem hoznak létre GPU-puffert, és a többiek részecskéit sem nullázzák (v0.8.8 előtt
  minden változás új puffert kért: a GPU-lefagyásos lövések közös pontja). Egy képkocka második renderje
  (Camera Preview) csak rajzol.
- **Overdraw-korlát** (2027-01-02): egy négyzet legfeljebb a viewport magasságának 35%-a lehet (közelebb a
  világbeli mérete zsugorodik), és a kamerához a fél méretének 4-szeresénél közelebbi részecske elhalványul,
  1-szeresénél (vagy a kamera mögött) egyáltalán nem rajzolódik (`particles/draw.wgsl`). Így egy közvetlenül a
  kamera előtti kitörés sem fedi le százszor a képernyőt. A GPU-terhelésvédelem a rajzolt hányadot csökkentheti
  (`ParticleRenderer::SetDrawFraction`; mind szimulálódik).
- **Szerkesztő:** *Create > Particle emitter* (az Outliner menüjében is). Edit módban csak a kijelölt kibocsátók
  futnak előnézetként (a többi nem látszik, így a tétlen szerkesztő tétlen marad), Play-ben mind, Pause
  megállítja, Play és Stop üresen indul. A játékkód `vt::ParticleEmitter`-ként éri el (SDK 0.7.0).

---

## 7. Renderer

**Állapot:** kész (3D forward út); a 2D út és a további utófeldolgozás tervben.

### 7.1 Rétegek

A `SceneRenderer` homlokzat birtokolja a GPU-jelenetet, a mesh-poolt, a rajzolási sort, az árnyékokat, a
kúptérképeket, a forward passt, a tone mappinget és a célokat; a lejátszó és a szerkesztő viewportja csak
vezérli. Alatta a vékony `engine/gpu` réteg: `GpuContext`, `GpuResources` (beküldési sorszámok, késleltetett
törlés), `GpuBufferArena`, `GpuMeshPool`, `ShaderCompiler` (forrástérképpel). Render graph nincs; a passok
sorrendje rögzített, és a *Compute Passes* panel mutatja őket.

### 7.2 Bind group konvenció (forward pass)

| Group | Tartalom |
|---|---|
| 0 | képkocka: kamera, idő, világmátrixok, renderelhetők, láthatóság |
| 1 | pass: fények, árnyéknézetek, árnyékatlasz, klaszterek |
| 2 | anyagok és kúptérkép-tömb |
| 3 | rajzolás: batch (dinamikus eltolás, így nem kell `indirect-first-instance`) |

### 7.3 GPU-vezérelt rajzolás

Közös vertex- és index-pool (32 bájtos vertexek), objektumadatok storage bufferben, compute culling,
batch-enként egy indirect rajzolás.

### 7.4 Árnyalási modellek

`IShadingModel` stratégia, a `SHADING_MODEL` permutáció választja ki; a modell egy WGSL fájl
(`shade_light`, `shade_ambient`). Első modell: Blinn-Phong,
`L = ka·ambient + Σ light·(kd·max(N·L, 0) + ks·max(N·H, 0)^Ns)`. Az anyagformátum bővíthető (később
microfacet, PBR). HDR (rgba16float) → ACES tone mapping → sRGB.

### 7.5 Fények és árnyékok

Clustered forward+ (16×9×24 klaszter, klaszterenként legfeljebb 63 fény). Fénytípusok: irány-, pont-, spot- és
**ambient** fény; az ambient fényeknek nincs helyük és árnyékuk, a jelenet ambient fényei összeadódnak
(`SceneAmbient`), és ha nincs egy sem, halvány alapérték (0,02) marad, hogy a megvilágítatlan oldalak ne
legyenek teljesen feketék. Egy közös árnyékatlasz
(Depth32Float, 4096², quadtree-csempék): irányfény legfeljebb 4 kaszkáddal, spotfény egy csempével, pontfény
hat csempével; a fénymátrixok a GPU-n számolódnak; 3×3 PCF.

### 7.6 Domborzat: cone step mapping (a thesis témája)

Anyagszintű `reliefMode`: `None`, `LinearSearch`, `ConeStep`. A kúptérkép importáláskor compute-tal készül a
magasságtérképből (CPU-referenciával ellenőrizve), csempézhető változatban is; a ray marching a thesis
WGSL-re portolt modulja (`engine/shaders/relief/`). Debug-nézetek: lépésszám-hőtérkép, magasság, kúpnyílás,
fényszám klaszterenként, normálok, unlit, anyag nélkül.

### 7.7 2D út, utófeldolgozás

Tervben: 2D (instanced sprite-ok, atlaszok, tilemap), bloom, FXAA/TAA.

---

## 8. Geometria: görbék, felületek, SolidMesh

**Állapot:** a görbék és felületek (G1–G5) kiadva a v0.2.0-ban, a paraméterezés (8.6) a 0.2.n során; a
CBT-tesszeláció, a SolidMesh és a további reprezentációk és szerkesztőműveletek az M10-ben.

### 8.1 Hatókör, döntések, a Geommod javításai

Görbék: Bézier, B-spline (tetszőleges fokszám, nyitott és zárt/periodikus), racionális (NURBS), törött vonal.
Felületek: Bézier és tenzorszorzat B-spline/NURBS. Interpoláció pontsoron és pontrácson át. Műveletek:
kiértékelés, deriváltak, normális, ívhossz, fokszámemelés és -csökkentés (Forrest), vágás (de Casteljau),
csomóbeszúrás (Boehm), legközelebbi pont. A kód: `engine/geometry/curves/` (CPU, double),
`engine/shaders/geometry/` (GPU).

| Döntés | Indok |
|---|---|
| Homogén kontrollpontok mindenhol, a racionális eset nem külön típus | a NURBS szinte ingyen (pontos kör) |
| Egy általános B-spline mag; a Bézier speciális csomóvektor, saját műveletekkel | kevesebb kód; stabil Cox–de Boor kiértékelés |
| Görbe és felület **asset-fájl** (`.vtcurve`, `.vtsurface`) | változó méret; a fájlszinkron, a hot reload és az export ingyen jön |
| A felület hálója a `GpuMeshPool`-ban, `MeshRenderer` rajzolja | a teljes GPU-út (culling, árnyék, picking, anyag) újrahasznosul |
| Kiértékelés compute-ban, **csak változáskor** | GPU-first, nincs képkockánkénti újraszámolás |
| CPU-referencia double-ben | tesztek, interpoláció, ívhossz, játéklogika, a GPU ellenőrzése |
| Befoglaló gömb a kontrollpoligonból (pozitív súlyok) | konzervatív a cullinghoz, nincs visszaolvasás |
| A görbe képernyőtérben vastagított vonal | a WebGPU vonala 1 pixeles |
| Fokszám ≤ 15, rács ≤ 256×256, görbe ≤ 4096 minta | fix méretű WGSL-tömbök, korlátos memória |

A Geommod hibái, amelyeket a port javít (mindegyikre teszt van):
- A B-spline-interpoláció sávjai egy oszloppal el voltak tolva: a görbe akár 7,6 egységgel elkerülte a
  pontokat. Helyette *The NURBS Book* A9.1: átlagolt csomók, sávos LU (zárt görbénél ciklikus megoldás).
- A Bézier-felület interpolációja 8–10 pont fölött rosszul kondicionált: double, 12×12-es korlát, a szerkesztő
  B-spline-t ajánl.
- A Bernstein-alak nagy fokszámnál pontatlan: Cox–de Boor (A2.2) a CPU-n és a GPU-n is.
- Elfajuló pontban a normális NaN volt: a szomszédos rácspontokból számolt tartalék.

### 8.2 Asset-fájlok

```json
{ "format": "verteron.curve", "version": 1, "kind": "bspline", "degree": 3, "closed": false,
  "points": [[0, 0, 0, 1], [2, 1, 0, 1], [4, 0, 2, 1], [6, 0, 0, 1]],
  "knots": null, "samples": 128, "domain": [0, 1],
  "interpolated": null }
```

- `kind`: `bezier`, `bspline`, `polyline`. A `points` homogén, de a fájlban nem szorzott (`[x, y, z, w]`).
- `knots: null` egyenletes clamped (zártnál periodikus) csomóvektor; megadva `points + degree + 1` hosszú,
  zártnál egy periódus `points + 1` nem csökkenő töréspontja (egy érték legfeljebb `degree`-szer ismétlődhet).
- `interpolated`: bemeneti pontok és paraméterezés,
  `{"points": [...], "parametrization": "centripetal", "exponent": 0.5, "intervals": [...]}` ([8.6](#86-paraméterezés)).
- `domain` (opcionális): a paramétertartomány; hiányában a csomók saját tartománya.
- `.vtsurface`: `degree: [p, q]`, `closed`, `size: [n, m]`, sorfolytonos `points`, `knots: [U, V]`,
  `resolution: [64, 64]`, `domain: [[a, b] | null, …]`, `interpolated` (a paraméterezés mezői irányonként
  `[u, v]` párok is lehetnek).
- Az olvasó tűrő: ismeretlen mezőt figyelmeztetéssel kihagy, hibás fájlt elutasít.

### 8.3 Katalógus és komponensek

A `ProjectGeometry` importálja az `assets/` alatti fájlokat: a felület mesh lesz a fájl projektútvonalával
mint névvel, a görbe `AssetKind::Curve` asset (`GeometryLibrary`: NURBS-forma, ívhossz-tábla, GPU-minták).
Módosításkor az azonosító megmarad, így a jelenet hivatkozásai érvényesek.

| Komponens | Szerep |
|---|---|
| `CurveRenderer` | vonalként rajzolja a görbét (szín, pixelvastagság, mélységteszt, `visibleInGame`) |
| `CurveSweep` | profil (kör, téglalap) kihúzása a görbe mentén forgatásminimalizáló keretekkel (double reflection); a háló a CPU-n készül, procedurális meshként (`SweepSync`) |
| `PathFollower` | haladás a görbén ívhossz szerint, állandó sebességgel, opcionális irányba fordulással |

A felület `MeshRenderer`-rel rajzolódik; görbe és felület az entitás lokális terében van.

### 8.4 GPU-folyamat

```mermaid
flowchart LR
    EDIT["Asset changed"] --> CPU["CPU: parse, validate,<br/>knots, interpolation"]
    CPU --> UP["Upload control points + knots"]
    UP --> EVS["Compute: surface<br/>positions, normals, UVs"] --> POOL["GpuMeshPool slice"]
    UP --> EVC["Compute: curve samples"] --> LINES["Screen-space line pass"]
    POOL --> SCENE["Culling, shadows, forward, picking"]
```

- `GpuGeometry` gyűjti a változott asseteket, és a képkocka elején egy compute passban értékeli ki őket
  (`nurbs.wgsl`, `curve_eval.wgsl`, `surface_eval.wgsl`). Az indexek a CPU-n készülnek, felbontásváltáskor.
- A GPU f32-ben, lokális térben számol; a CI a CPU-referenciával veti össze (eltérés kb. 1e-6).
- `CurveLineRenderer`: szegmensenként egy quad, állandó pixelvastagság, mélységteszttel.
- A felület tesszelálása `ISurfaceTessellator` mögé kerül, amikor a CBT elkészül; ma rögzített rács.

### 8.5 Szerkesztő

- *Create > Curve* (Bézier, B-spline, NURBS-kör zárt görbeként, törött vonal) és *Create > Surface* (Bézier-folt,
  B-spline-folt, domb): új fájl az `assets/curves/` vagy `assets/surfaces/` alatt, és egy entitás.
- A kijelölt alakzat kontrollpoligonja és pontjai a viewport fölött; kattintás és Shift+kattintás jelöl, a
  Move gizmó mozgat (interpolált alakzatnál a bemeneti pontokat).
- Details: fokszám, zártság, minták vagy felbontás, paraméterezés, pont pozíciója és súlya, pont
  beszúrása és törlése, interpolálás és visszaalakítás, Bézier-fokszámemelés és -csökkentés, vágás `t`-nél új
  assetbe, csomóbeszúrás, egyenletes csomók.
- Minden szerkesztés egy visszavonási lépés (a húzások összeolvadnak). A műveletek a `CurveEditing`-ben
  vannak (másolaton dolgoznak, csak érvényes eredményt adnak); a célpontot és a kijelölést a `GeometryEditor`
  kezeli. A fájlok mentéskor íródnak; a kívülről módosított fájl hot reloaddal frissül.

### 8.6 Paraméterezés

`ParameterSpacing` (mód és beállítások) az interpolált görbéken, felületeken irányonként (u, v):
- **egyenletes**, **húrhossz**;
- **centripetális** állítható kitevővel (`exponent`, 0–1; 0,5 az alapérték, 0 az egyenletes, 1 a húrhossz);
- **Foley–Nielson** (euklideszi távolsággal): `dᵢ · (1 + 3/2 · θ̂ᵢ · dᵢ₋₁/(dᵢ₋₁ + dᵢ) + 3/2 · θ̂ᵢ₊₁ ·
  dᵢ₊₁/(dᵢ + dᵢ₊₁))`, ahol `θ̂ = min(π − θ, π/2)`, nyitott végen 0;
- **ívhosszt közelítő:** húrhosszal indul, majd a görbe adatpontok közti ívhosszai lesznek a következő
  csomóközök, amíg a változás 10⁻⁹ alá nem csökken (legfeljebb 30 lépés). A fixpont-iteráció cikcakkos adaton
  divergál, ezért amint a változás nő, megáll az utolsó jó paraméterezésnél. Pontos ívhossz-paraméterezés
  csak egyenesre létezik; a pontos ívhossz szerinti mozgás az ívhossztáblán át megy;
- **kézi:** szakaszonként egy pozitív relatív érték (`intervals`). Váltáskor a mostani paraméterekből indul;
  pontbeszúrás, -törlés, zárás és nyitás közben követi a szakaszokat.

Felületen minden mód a sorok vagy oszlopok paramétereinek átlaga; az ívhossz-mód nagy rácson legfeljebb 16
vonalat mér 8 lépéssel.

**Paramétertartomány** (`domain`, felületen irányonként): a csomóvektor affin leképezése `[a, b]`-re, az alak
nem változik; megadás nélkül a csomók saját tartománya (így a vágott felek `[0, t]` és `[t, 1]`). A
játékkód lekérdezései ívhosszt használnak, ezért a tartomány őket nem érinti.

További műveletek: **csomók a kontrollpoligonból** (szabad B-spline-ra, a választott móddal) és
**újramintavételezés ívhossz szerint** (N egyenletes ívhosszú pont, újrainterpolálva; az alak kissé változik).

Tervben: a görbékből épített felületek (loft, Coons-folt) a forrásgörbék paraméterezését öröklik, vagy közös
paraméterezést kapnak, a felületépítő műveletekkel együtt.

### 8.7 Játékkód

Module ABI 4, SDK 0.3.0: `vt::FindCurve`, `vt::CurveLength`, `vt::CurvePoint`, `vt::CurveTangent`,
`vt::CurveClosest` (ívhossz szerint, a CPU-referencián át; `ParallelEach`-ből is hívhatók), valamint a
három komponens. A `vt new` kezdőprojektjében egy kocka követ egy görbét. Az export a görbéket és felületeket
az `assets/` mappával együtt viszi.

### 8.8 SolidMesh

**Állapot:** tervben (M10), előtte megbeszélés. Háromszöghálózat-reprezentáció zárt testekre, explicit élek nélkül
(kb. 24 szám csúcsonként; a szerzők mérése szerint Loop-felosztásban kb. 10× gyorsabb a half-edge-nél). A
szerkesztőműveletek compute-ban futnának. A zárt felületre vonatkozó megszorítás nem végleges: a felhasználó
egy korábbi dolgozatában foglalkozott a megkerülésével. Addig a nyitott hálók indexelt háromszöghálóként
renderelhetők; az importálás ellenőrzi a zártságot (`IsClosedManifold`).

---

## 9. Shader rendszer

**Állapot:** a preprocesszor és a motor shader-könyvtára kész; a projekt saját shaderei (betöltés,
hot reload, a WGSL Preview panel) tervben.

```mermaid
flowchart LR
    SRC["Project shaders/**/*.wgsl"] --> PRE["Preprocessor"]
    LIB["engine/shaders/**/*.wgsl<br/>(embedded at build time)"] --> PRE
    PRE --> MAP["Source map"]
    PRE --> CSM["CreateShaderModule"] --> INFO["Compilation info → source files"]
```

Direktívák: `#include`, `#define`, `#undef`, `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`
(teljes C-szerű kifejezések), `#pragma once`, `#pragma permutation NAME v1 v2 …`, `#error`, `#warning`.
Névtérgyökerek: `engine/` (csak olvasható könyvtár) és `project/` (a projekt `shaders/` mappája); az
`#include <engine/...>` a könyvtárból, az `"x.wgsl"` a saját gyökérhez, a `"./x.wgsl"` a fájlhoz képest
old fel, a gyökérből kilépni nem lehet. Körkörös include-ot jelez.

---

## 10. Játék UI rendszer

**Állapot:** alapeszközök kész (M8); képek, elrendező konténerek (sor, oszlop, rács), több soros szöveg,
szövegbevitel később; az érintés- és gamepad-vezérlés az M10-ben.

- **Komponensek** (`engine/ui`, a jelenet része, ECS-ben): `UiRect` (horgony, pivot, eltolás, méret, réteg),
  `UiPanel` (lekerekített, színes téglalap), `UiText` (egysoros UTF-8 szöveg, igazítás), `UiButton` (állapotszínek;
  `hovered`, `pressed`, egy képkockányi `clicked`, `clicks`), `UiSlider` (vízszintes; `value`, `changed`). A
  `UiRect` a szülő `UiRect`-jébe kerül (`Parent`), különben a képernyőbe. Egység: UI-pixel, a képernyő 1080
  UI-pixel magas, így az elrendezés minden felbontáson ugyanúgy néz ki. A `Visibility` (rejtett a játékban)
  az egész részfát elrejti.
- **Rendszer** (`UiSystem`, CPU, GPU-független): elrendezés (szülő előbb, testvérek réteg és létrehozás
  szerint), bemenet (a legfelső panel, gomb vagy csúszka kapja az egeret; a szöveg átengedi) a játékkód
  előtt, majd rajzlista: négyszögek és takarók.
- **Betűkészlet:** TrueType (Inter) betöltéskor SDF-atlaszba sütve (stb_truetype; ASCII, Latin-1, Latin
  Extended-A, pl. ő, ű), így egy atlasz minden méretben éles.
- **Renderelés: a UI réteg fut elsőként.** A `SceneRenderer` a 3D passok előtt az átlátszatlan panelek és
  gombok belső téglalapját a közeli síkra írja a mélységbe (*UI occluders*, csak mélység). A mögöttük lévő
  jelenetet így a korai mélységteszt eldobja, a Hi-Z takarási culling pedig a teljesen kitakart objektumokat
  ki sem rajzolja. A UI színei a tónusleképezés után kerülnek a kimenetre (*Game UI*: lekerekített téglalapok
  és SDF-glifák, premultiplikált alfával), így a tone curve nem torzítja őket.
- **Szerkesztő:** *Create > UI* (Panel, Text, Button, Slider); *View > Game UI* (Edit módban is látszik);
  Play módban a viewport egere hajtja. Takarás csak a játéknézetben (a szerkesztő kamerája mögé lát).
- **Játékkód** (SDK 0.6.0, ABI 6 változatlan): `vt::UiRect`, `vt::UiPanel`, `vt::UiText`, `vt::UiButton`,
  `vt::UiSlider`.

---

## 11. Felhasználói C++ játékkód

**Állapot:** kész (M5, a görbelekérdezések M7).

### 11.1 SDK homlokzat

Egyetlen header (`sdk/include/verteron/sdk.h`), a modul ABI-ja a `verteron/abi.h`-ban:

```cpp
#include <verteron/sdk.h>

struct Spin {
    float speed = 1.0f;
};
VT_COMPONENT(Spin, 1 /*version*/, VT_FIELD(speed, vt::Range(0.f, 10.f)));

static void SpinSystem(vt::SystemContext& ctx) {
    const float dt = ctx.DeltaTime();
    ctx.Each<vt::LocalTransform, const Spin>([dt](vt::LocalTransform& t, const Spin& s) {
        t.Rotate(vt::vec3{0, 1, 0}, s.speed * dt);
    });
}

VT_GAME_MODULE(registry) {
    registry.Component<Spin>();
    registry.System("Spin", vt::Phase::Update, SpinSystem);
}
```

- Fázisok: `Start` (Play indításakor), `Update`, `LateUpdate`. A `const T` csak olvasást jelent.
- `ParallelEach` / `ParallelEachWithEntity` (ABI 3): a chunkokat a job system workerei dolgozzák fel; a
  függvény csak a kapott komponenseket módosíthatja, naplózhat, billentyűt és görbét kérdezhet; más
  host-hívás a rendszert hibával leállítja.
- A `SystemContext` entitást hoz létre és töröl, komponenst ad és vesz el (a rendszer után, késleltetve),
  billentyűt kérdez (`KeyDown`), naplóz (`vt::Log`).
- **Játékfolyam és assetek** (ABI 8, SDK 0.8.0):
  - `Clone(e)`: az entitás másolata minden komponensével és leszármazottjával; a belső `Parent`-hivatkozások
    a másolatokra mutatnak, a másolat az eredeti szülője alá kerül. A gyökér azonnal megvan, a komponensei
    és a gyerekei a rendszer végén (mint az `Add`). Így a jelenetben elrejtett „prefab” kódból
    sokszorosítható.
  - `FindMesh` / `FindMaterial`: a szerkesztőben látható név szerinti azonosító a `vt::MeshRenderer`-hez
    (-1, ha nincs).
  - `ResetScene()`: a képkocka rendszerei után a jelenet visszaáll a játék indulásakori állapotára
    (entitások, komponensek, fizikai testek, gravitáció, időskála), és újra lefutnak a `Start` rendszerek.
    A modul és a globális változói megmaradnak; a lenyomva tartott billentyűk is. A szerkesztő a Play
    pillanatképét, a lejátszó a betöltéskori pillanatképet állítja vissza.
  - `SetTimeScale(s)` / `TimeScale()`: a világ ezzel a sebességgel fut (fizika, animáció, útkövetés, Spin,
    részecskék, `DeltaTime`); 0 megállítja, közben a játék UI és a bemenet működik (játékbeli menü). Az
    `UnscaledDeltaTime()` nem skálázott. Induláskor és visszaállításkor 1.
  - A `vt::Visibility`, `vt::MeshRenderer`, `vt::Light` és `vt::Spin` is elérhető (a motor oldalán
    `static_assert` őrzi az elrendezést).
- A játékkód szabadon álló C++20 + a szabványkönyvtár csak headerből álló része. A libc++ lefordított része
  (`std::string`, `std::unordered_map`, iostream …) nem linkelhető oldalmodulba; a fordító ezt a függvény C++
  nevével és tanáccsal jelzi (pl. `vt::String<N>`). `thread_local` nem engedélyezett.
- Engedélyezett importok egyetlen forrásból: `sdk/module-imports.txt` (betöltő és fordító is ezt olvassa).
- Az ABI csak bővül: régebbi SDK-val fordított modul újabb motorban is fut.

### 11.2 Fordítási módok

A kimenet mindig áthelyezhető WASM oldalmodul (`build/game.wasm`). A szerkesztő és a lejátszó ugyanazzal a
saját betöltővel tölti be; az export a kész modult csomagolja, nem linkel statikusan (így azonnali, és a
szerkesztőben tesztelt kódút fut; a statikus link később `vt export --static` lehet).

Fordítás a szerveren (`compiler` szolgáltatás) vagy helyben az SDK-val ([4.4](#44-sdk-kiadás)):
- `vt build` a `src/**`-t fordítja (objektum-gyorsítótár a `build/cache/`-ben), ugyanazzal a kóddal,
  kapcsolókkal (`sdk/module-flags.json`), forrásszabályokkal és importellenőrzéssel, mint a szolgáltatás;
- `vt export` a játszható mappát írja (a lejátszó az SDK `player/` mappájából);
- a CMake-csomag az IDE-knek ad `compile_commands.json`-t (a forrásszabályokat nem alkalmazza);
- a szerkesztő a helyi munkamappán át veszi át a `build/game.wasm`-ot; fordító nélküli szerveren ez az út.

### 11.3 Fordítási folyamat

```mermaid
sequenceDiagram
    participant E as Editor (WASM)
    participant B as Bridge (page JS)
    participant A as App service
    participant C as Compiler service
    E->>B: build (Ctrl+B, or a saved src/ file after 0.8 s)
    B->>A: POST /api/projects/:id/builds {files: src/**}
    A-->>B: 202 {id, state: queued}
    A->>C: POST /compile (internal network, Bearer token)
    C->>C: source policy, em++ per file (object cache), link, import check
    C-->>A: {ok, log, diagnostics, module}
    B->>A: GET /api/builds/:id?state=... (long-poll)
    B->>A: GET /api/builds/:id/module
    B-->>E: files_changed [build/game.wasm]
    E->>E: stop Play, hot reload with state transfer (11.5)
```

- `BuildService` (app): memóriában, projektenként legfeljebb egy várakozó build (az újabb a forrásait cseréli),
  az eredmény 10 percig letölthető. Fordító nélkül a build állapota `unavailable`.
- Fordítószolgáltatás (`verteron-compiler` image, opcionális): csak a belső hálózaton, adatbázis és internet
  nélkül, közös tokennel (`COMPILER_SECRET`); egyszerre egy feladat; csak olvasható gyökér, tmpfs `/tmp`,
  memória- és folyamatkorlát. Az image az Emscriptenből csak a szükséges eszközöket veszi át, fagyasztott
  gyorsítótárral.
- Forrásszabályzat (`server/src/compiler/sourcePolicy.ts`): fájlnevek és méretek, majd tokenszintű vizsgálat.
  Tiltott: makróval számolt, abszolút vagy `..` include; platform-headerek; `#embed`, `#include_next`,
  `#line`, `#pragma` (az `once` kivételével), `_Pragma`, `__has_include`; inline assembly; `EM_JS`/`EM_ASM`;
  egyedi import/export nevek; `thread_local`; tokenösszefűzés (`##`).
- Fordítás: rögzített kapcsolók, `-nostdinc`, az em++ saját include-listája, minimális környezet, fájlonkénti
  időkorlát, tartalom szerinti objektum-gyorsítótár (`compile_cache` kötet, LRU, 512 MB). A kulcs része a
  motor kiadásának verziója is (`VERTERON_VERSION`), a fordító, az SDK-headerek tartalma és a kapcsolók
  mellett, így két motorverzió sosem osztozik objektumon. *File > Force rebuild* (Ctrl+Shift+B) a
  gyorsítótár nélkül fordít (`{force: true}` → `{noCache: true}`); a friss objektumok felülírják a régieket.
- Modul-bélyeg: minden szerveres build a `build/game.wasm` mellé a `build/game.engine` fájlba írja a motor
  verzióját. Projekt megnyitásakor a szerkesztő nem futtat olyan tárolt modult, amelynek a bélyege hiányzik
  vagy más motort nevez, ha a projektben van forrás: újrafordítja, a jelenet játékkomponensei addig
  várakoznak; ha a build nem ad modult (hiba, fordító nélküli szerver), a tárolt modul fut figyelmeztetéssel.
  (v0.8.9 előtt a régebbi motorral fordított, a projektben mentett modul futott tovább.)

### 11.4 Saját modulbetöltő (szivárgásmentes hot reload)

Az Emscripten `dlclose`-a nem szabadítja fel a modul memóriáját, ezért saját betöltő kezeli a teljes
életciklust (`engine/module/`):

```mermaid
sequenceDiagram
    participant L as ModuleLoader
    participant H as ModuleHeap
    participant T as TableAllocator
    participant M as User module
    Note over L: Load
    L->>L: parse dylink.0, check imports (allowlist)
    L->>H: data segment, shadow stack, module heap
    L->>T: reserve function-table slots
    L->>M: instantiate (memory, table, bases, malloc/free bound to the heap), then on every worker
    L->>M: relocations, constructors, vt_module_register
    Note over L: Unload
    L->>M: shutdown, static destructors
    L->>L: unregister systems and components
    L->>T: null out and release the slots (all threads)
    L->>H: release everything in one step
```

- Fordítás: `-sSIDE_MODULE=2 -matomics -mbulk-memory --shared-memory`, `-pthread` nélkül (az TLS-importokat
  hozna). Saját 64 KB-os árnyékverem a modulheapből, saját `__stack_pointer`.
- A modul minden foglalása a saját `ModuleHeap`-jében van; a kirakás a modul által elszivárogtatott memóriát
  is felszabadítja. 200 újratöltés után a tábla és a memória mérete változatlan (teszt).
- Szálanként: a modul minden workeren ugyanazokkal a bázisokkal példányosodik (`RunOnEachWorker`); az
  adatszegmenst és a konstruktorokat csak a fő szál futtatja. Betöltés és kirakás képkocka-határon.
- Hibatűrés: a hívásokat JS-burkoló fogja (`try/catch`), egy trap hibaként jön vissza; a veremmutatókat a
  burkoló és a `ResetStacks` állítja vissza.
- Aszinkron fordítás: `BeginLoad` (`WebAssembly.compile` a háttérben) → `Poll`; egy újabb build lecseréli a
  folyamatban lévőt.

### 11.5 Hot reload

Az új modul példányosítása → a régi komponensek állapota nyers bájtként és típusleírással mentve → a régi
regisztrációk törlése és kirakás → az új regisztrálása → visszatöltés mezőnév szerint (azonos típus és
méret; az új mezők alapértéket kapnak). Hibás új modulnál a régi marad. Play módban a szerkesztő előbb
leállítja a Play-t, és utána törli a visszavonási előzményeket. A be nem töltött játékkód komponensei a
jelenetben megmaradnak (`PendingComponent`), és a típus regisztrálásakor visszakerülnek.

### 11.6 Bemenet (billentyűzet és egér)

**Állapot:** kész (M8; SDK 0.6.0, module ABI 7). Érintés és gamepad: M10.

- **Állapot** (`engine/input/InputState`): lenyomott billentyűk (a böngésző `keyCode`-jai, ismétlés nélkül) és
  egérgombok, a képkockán belüli `pressed`/`released`, az egér helye (a játék képének pixelei), a képkocka
  elmozdulása és görgetése. A futtató képkocka végén (`EndInputFrame`) törli az egy képkockás értékeket;
  fókuszvesztéskor minden felenged.
- **Akciók** (`engine/input/InputActions`): minden akciót egyformán a projekt **leírófájlja**, a
  `settings/input.vtinput` (`verteron.input` v1) ír le: név, típus (`button`/`axis`), opcionális leírás és
  kötések (lehet üres). Kódbeli regisztráció nincs: a játékkód a modul törzsében név szerint kéri
  (`game.Action("Jump")`, `inputActionFind`; azonos név azonos azonosító). A térképből hiányzó akció sosem
  sül el (figyelmeztetés a naplóban); a térkép változása futás közben azonnal hat. A gomb akció bármelyik
  kötésére lenyomott; a tengely a lenyomott billentyűk/gombok `scale` értékeit összegzi (-1..1 közé vágva),
  és hozzáadja az egértengelyek `scale` × elmozdulását.
- **Szerkesztés:** a szerkesztő *Input* panelje (*Window > Input*) szerkeszti (visszavonható, Play közben is
  azonnal hat); az export a játékcsomagba teszi; az új projekt (és a `vt new`) a kezdő kód akcióival
  (`Move X`, `Move Z`) kapja meg (`sdk/templates/settings/input.vtinput`).
- **Használat a kódban** (`editor/core/InputUsage`): a szerkesztő az `src/` forrásait betöltéskor és minden
  forrásváltozáskor átnézi; egy akció használati helyei a nevével egyező sztringliterálok (megjegyzésen
  kívül, fájl:sor), a kért nevek az `Action("...")` hívások literáljai.
- **SDK:** `vt::Action` (`Down`, `Pressed`, `Released`, `Value`), közvetlen lekérdezések (`vt::KeyHeld`,
  `vt::KeyPressed`, `vt::MousePressed`, `vt::MouseDelta`, `vt::MouseWheel`, `vt::MousePosition`) és
  `vt::LockPointer` (a böngésző Pointer Lock API-ja; a kérést a futtató a képkocka végén teljesíti, az Esc
  mindig felold, a Stop is). A lekérdezések párhuzamos query-ből is hívhatók (csak olvasnak).
- **Szerkesztőben** Play módban a viewport egere és (szövegmező fókusza nélkül) a billentyűzet a játéké;
  Pause alatt az elmozdulás nem gyűlik. A játék bemenete a renderelőtől és a UI-képkockától független: a
  billentyű-, egérgomb-, mozgás- és görgőesemények közvetlenül a `GameCodeController`-be mennek, az
  `InputState` a két képkocka közötti éleket gyűjti, a játék UI-ja pedig a `UiPointer` `pressed`/`released`
  éleit kapja, így a két képkocka közé eső teljes kattintás is számít, és egy lenyomott gomb felengedése
  mindig eljut a játékhoz. A viewport panel csak a kép helyét és takartságát adja. Az `UpdateUiInput` minden
  képkocka elején a világ összes gombját és csúszkáját nullázza (a rejtetteket is): egy saját oldalát
  elrejtő gomb nem maradhat „clicked”. A játék a Play indításakor kapja meg a bemenetet. Egyedül a **Shift+Esc**
  adja vissza a szerkesztőnek: a pointer lock feloldódik, és a játék nem kap billentyűt, egeret, UI-kattintást,
  és a pointert sem foghatja el. A bemenet csak a viewportra kattintva tér vissza a játékhoz, és ez a kattintás
  nem a játéké; addig a viewport tetején egy felirat jelzi. Pointer lock alatt a böngésző az Esc-et magának
  tartja (feloldja a zárat, a billentyűt legfeljebb utána adja tovább), ezért a zár elvesztése lenyomott
  Shifttel is Shift+Esc-nek számít. Az Esc-et zárolt pointer mellett a játék nem kapja meg (ablakos módban a
  böngészőtől nem vehető el; a Keyboard Lock API csak teljes képernyőn működik), ezért egy játék menüje ne az
  Esc-en legyen (a Spire-é a P); a zár elvesztését a játék `vt::PointerLocked()`-ból látja. A zár nélkül is a
  játéknál marad a bemenet, a viewport sarkában egy felirat mondja, hogy a Shift+Esc adja vissza. A zárolt pointer nyers
  egérmozgást kér (`unadjustedMovement`, ahol támogatott; `?rawpointer=0` az URL-ben kikapcsolja), mert a
  Chromium igazított mozgása néha egy eseményben nagyot ugrik. A GPU-eszköz elvesztésekor a hibaoldal és a
  napló a szerkesztő állapotát (mód, entitások, fények, emitterek), az utolsó pointer lock kérés idejét és azt is
  kiírja, hány képkockával előtte változtak utoljára a rajzolt mesh-ek, a fények és a részecske-emitterek.
  Diagnosztikához a `?gpu=` URL-paraméter (vesszővel: `noparticles`, `nolights` – pont- és spotfények,
  `noshadows`, `noocclusion`) kikapcsolja a renderelés adott részét.
- **GPU-terhelésvédelem** (`render/GpuLoadGovernor`, 2027-01-02; szerkesztő és lejátszó): a Windows kb. 2 s után
  alaphelyzetbe állítja a be nem fejeződő GPU-t (TDR), a böngésző ekkor elveszti az eszközt. A WebGPU a beküldött
  munkát nem tudja megszakítani, ezért a védelem előtte lép: a `GpuResources` minden beküldés idejét méri (a
  beküldéstől az `OnSubmittedWorkDone`-ig); legfeljebb 2 befejezetlen képkocka lehet, különben a képkocka kimarad
  (nincs növekvő sor); egy 250 ms-nál lassabb (vagy még mindig futó) beküldés után egy szinttel könnyít:
  kevesebb részecske (25%), nincs részecske, nincs árnyék, csak irányfény. 10 s nyugalom (ismételt könnyítés
  után hosszabb) után egy szinttel visszaáll. A váltás a naplóba kerül, az állapot a GPU-vesztés szövegébe is.
  Egyetlen, egyből 2 s fölé ugró beküldésen nem segít. `?gpu=noprotection` kikapcsolja. **GPU Monitor panel**
  (Window menü, diagnosztika): beküldési idők grafikonja, befejezetlen és kimaradt képkockák, a szint, a védelem
  kapcsolója és az **adaptív részecskekeret** (`?gpu=adaptive`): 33 ms fölött kevesebb, alatta több részecske.
- **Passonkénti beküldés** (szerkesztő, 2027-01-02): a `SceneRenderer` minden passt (a compute lépéseket is
  külön: geometria és transzformációk, részecske-szimuláció, árnyék-előkészítés, fényklaszterek, culling, Hi-Z és
  késői culling; árnyéktérképek, forward early/late, részecskék, görbék) címkézett, külön beküldésben ad át
  (`SetSplitSubmissions`); a `GpuResources` az utolsó 32 beküldést címkével és idővel tartja. GPU-vesztéskor a
  hibaoldal és a napló felsorolja az utolsó 16-ot („'shadow maps' 3.1 ms, 'forward early …' unfinished after
  2150 ms”, `|` a képkocka vége): a befejezetlen vagy nagyon lassú a gyanús pass. A forward early beküldése a
  böngésző saját indirekt rajzolás-ellenőrző compute lépését is tartalmazza. `?gpu=onesubmit` egy beküldésben
  hagyja (ahogy a lejátszó; az a naplóba írja a listát).

---

## 12. Szerkesztő

**Állapot:** kész (M3–M4, a 0.2.1 javításaival).

### 12.1 Bővíthető panelrendszer

```cpp
class IEditorPanel {
public:
    virtual ~IEditorPanel() = default;
    virtual PanelInfo Info() const = 0;               // id, title, default dock slot, open by default
    virtual void OnGui(EditorContext& ctx) = 0;
    virtual RedrawPolicy Redraw() const { return RedrawPolicy::OnInput; }
    virtual void OnEvent(EditorContext& ctx, const EditorEvent&) {}
};
// Explicit registration (editor/panels/BuiltinPanels.cpp): static self-registration is dropped by the linker.
registry.Register<OutlinerPanel>();
```

- Panelek: Viewport, Outliner, Details, Content Browser (modellek, alakzatok, anyagok, fájlkezelő), Output
  Log (tördelt sorok; kattintással, Shift- és Ctrl-kattintással kijelölhető, Ctrl+C-vel és a helyi menüből
  másolható, a *Copy all* a teljes naplót másolja), Compute Passes, Settings, Code Editor, Uploads. A projekt
  importja alatt egy modális ablak blokkolja a szerkesztőt (`EditorContext::Blocked`: nincs gyorsbillentyű,
  a játék nem kap bemenetet). A panelek csak az `EditorContext` homlokzatot és az
  eseményeket látják. A panel a fülén maximalizálható; a szerkesztő teljes képernyőre váltható.
- Szerkesztési modell: minden módosítás `IUndoableCommand` (256 lépés, a húzások összeolvadnak);
  létrehozás és törlés `EntitySnapshot`-tal ugyanazokat az entitásokat (index + generáció) állítja vissza.
- Play mód: a világ pillanatképe, a rendszerek futnak, a módosítások nem kerülnek a verembe; Stop pontosan
  visszaállít. Play alatt az aktív kamerán át néz (*Game camera*), és nincs kijelölés.
- Kijelölés GPU-pickinggel (rg32uint pass), körvonal és rács overlay-passban; elrejtés a szerkesztőben
  (Outliner szem) és a játékban (`Visibility`).
- Kinézet és dokkelrendezés: [design/VisualDesign.md](design/VisualDesign.md).

### 12.2 Munkamappa (File System Access API)

- A mappaválasztó csak gombra nyílik (*File > Open local folder*). Mappa nélkül a szerkesztő Monacóval és
  szerveroldali tárolással teljes értékű.
- A handle IndexedDB-ben marad; újratöltés után *Reconnect* kér engedélyt. Első csatlakozáskor ütközésnél
  választani kell (a projekt vagy a mappa nyer), utána kétirányú tükrözés; a saját írásokat a tartalom-hash
  ismeri fel. Változásfigyelés: `FileSystemObserver`, tartalékként polling.

### 12.3 Monaco

Mindig elérhető, első megnyitáskor töltődik le (`monaco-editor` ESM-ből csak az `editor.api` + C++ és WGSL
színezés, kb. 3 MB). Nincs kódkiegészítés, nyelvi worker, minitérkép. Munkamappa esetén oda ír. A fájl a
fájlkezelőben dupla kattintással nyílik; Ctrl+S ment, Esc bezár. Az ablak a címsoránál mozgatható, minden
szélén és sarkán átméretezhető (a böngészőablakon belül marad), teljes képernyőre tehető (Fullscreen API,
ennek hiányában a böngészőablakot tölti ki; dupla kattintás a címsoron is); a gombok ikonok. Demó módban a Code Editor panel csak
olvasható előnézet.

### 12.4 Mentések és autosave

```mermaid
flowchart LR
    CH["Change"] --> DIRTY["Working copy dirty"]
    DIRTY -->|"every 2 min, Edit mode<br/>+ on tab hide"| AS["Autosave slot (overwritten)"]
    DIRTY -->|"Ctrl+S / Save version"| MS["Manual save (max 5)"]
    MS -->|"limit reached"| DLG["Dialog: replace a save / export"]
    AS --> SRV[("Server")]
    MS --> SRV
```

- Csak a hiányzó blobok töltődnek fel. A rejtett lapon a JS hívja a `_vt_editor_autosave_now`-t.
- Rendszermentés (`system`, egy hely): törő motorfrissítés előtt a szerver a legutóbbi mentést ide másolja
  ([16](#16-verziókezelés-és-kompatibilitás)); a blobok nem duplikálódnak, a kvóta nem változik.
- Projektexport: a teljes projekt ZIP-ben, a böngészőben előállítva.

### 12.5 Feltöltő modul

Fájl a canvasra ejtve vagy *Import…* gombbal → típus-, méret- és kvótaellenőrzés → SHA-256 → a szervertől
lekérdezve, hiányzik-e → kis fájl egyben (≤ 8 MiB), nagy darabolva (4 MiB-os darabok, sorrendben,
folytatható) → importálás → munkamappa és asset-adatbázis. Az *Uploads* panel fájlonként mutatja a haladást.
Tervben: az ImGui-ban rajzolt célterületek (ma HTML-réteg), szüneteltetés és megszakítás a panelen.

### 12.6 Renderelés ritkítása (csak a szerkesztőben)

Képkocka csak bemenetre, szerkesztőeseményre, aszinkron GPU-válaszra (picking, statisztika), kamera-repülésre,
`Continuous` panelre vagy Play módban készül; bemenet után 0,75 s-ig folytatódik (ImGui időalapú áttűnései).
Üresjáratban sem `NewFrame`, sem felületkérés nincs. A viewport-kép csak akkor renderelődik újra, ha a
jelenet, a kamera, a kijelölés, a nézet vagy a méret változott. Play módban minden képkocka renderel.

### 12.7 Szerkesztési segédek

- **Vágólap:** a böngésző a vágólapot csak a `copy`/`paste` eseményeknek adja. Beillesztéskor a Ctrl/Cmd+V-vel
  egy időben érkező `paste` esemény szövegét az ImGui saját beillesztése olvassa (a kijelölt szöveg cserélődik).
  Másoláskor és kivágáskor a fókuszált szövegmező kijelölése előre a `copy`/`cut` eseményhez kerül, mert az
  esemény a következő képkocka előtt fut. A Cmd a Ctrl-lal egyenértékű (Mac).
- **Csoportok:** *Create > Group*, illetve *Edit > Group* / Outliner *Group selection* (Ctrl+G): a kijelölés
  legfelső elemei egy új „Group” entitásba kerülnek a középpontjukban (közös szülő alatt, különben a gyökérben),
  világtranszformációjuk megmarad; egy visszavonási lépés. Ha egy kijelölt elemet húzunk, a teljes kijelölés
  mozog. A csoport egy gyerekekkel rendelkező üres entitás (nincs külön komponense, a jelenetformátum változatlan).
  Az Outliner sorára (nem csak a sor végén lévő szem gombra) húzva az elem a sor entitása alá kerül, az üres
  területre húzva a gyökérbe; a jobb gombos menü is a teljes soron nyílik (v0.9 előtt a szem gomb vitte el).
- **Entitás-vágólap** (`core/EntityClipboard`): *Cut / Copy / Paste* (Ctrl+X/C/V, Edit menü, Outliner menü;
  ott *Paste as child* is). A kijelölés legfelső részfáinak másolatát tartja (komponensenként típusnév és
  bájtok; a Parent a beillesztéskor épül újra), így kivágás után és többször is beilleszthető; a játékkód
  újratöltése után a már nem létező típusok kimaradnak. A beillesztés egy visszavonási lépés, a gyökerek a
  világbeli helyükön maradnak, a Ctrl+V az elsődleges kijelölés mellé (a szülője alá) illeszt.
- **Típusfelirat:** a Details panel fejléce az entitás pontos típusát mutatja a komponensekből (pl. „Spot light”,
  „Mesh · dynamic body”, „UI button”, „Group”).
- **Camera Preview panel:** a kijelölt kamera, különben a jelenet aktív kamerájának képe. A közös
  `SceneRenderer` rajzolja a képkocka fő beküldése után, külön beküldésben, a viewport méretében (így a
  célpufferek és a Hi-Z nem méreteződnek oda-vissza), a játék görbéivel és UI-jával. Lusta: csak akkor renderel,
  ha a panel látszik, és a kamera, a jelenet, a méret vagy a nézet változott. Play és Pause módban nem renderel
  (a játéknézet úgyis az aktív kamerát mutatja; 2027-01-02, a GPU-lefagyások kizárásos vizsgálatának első lépése). *Create > Camera*
  a szerkesztő kamerájának helyén és irányában hoz létre kamerát (inaktívat, ha már van aktív).
- **Physics panel:** a jelenet fizikai beállításai ([6.4](#64-fizika)).
- **Window menü:** minden szerkesztőablak (panel) innen nyitható, ábécérendben; megnyitáskor előtérbe kerül.
  Más menü nem nyit panelt.
- **Input panel** (*Window > Input*): a projekt összes akciója egyformán ([11.6](#116-bemenet-billentyűzet-és-egér)):
  név (mező elhagyásakor nevez át), Button/Axis, leírás, kötések; *+ Add action*; *+ Key* a következő
  billentyűleütést köti (az alkalmazás ilyenkor nem adja tovább a felületnek, Esc megszakít), *+ Mouse*
  egérgombot vagy -tengelyt; tengelynél a `scale` húzható. Minden akció mutatja, hány helyen használja a kód
  (a helyek tooltipben); bármelyik törölhető, de ha a kód használja, megerősítést kér a helyek listájával.
  A kódban kért, de nem definiált akciók külön listában jelennek meg (*Define*).
- **Demók:** *File > Load demo > Demo* a motor demójelenetét tölti be (a jelenetet cseréli); *Spire* a
  belső nézetes mintajátékot (jelenet, játékkód, input map; [games/Spire.md](games/Spire.md)) a nyitott
  projektbe: megerősítés után a `demos/spire` fájljai (a szerkesztőbe ágyazva) felülírják a projektéit, a
  projekt saját `src/` fájljai törlődnek, majd a szokásos fájlváltozás-folyamat betölti az asseteket, és a
  kód lefordul. Projekt nélkül (demó módban) a menüpont tiltott. A *Spire GPU tests* almenü a Spire egy-egy
  funkció nélküli változatát tölti be (GPU-lefagyás keresésére): *No particles* (egy emitter sem), *No game
  lights* (a játék által másolt sablonoknak nincs fénye, így a játék nem hoz létre fényt), *No relief* (a
  `Spire.mtl` `disp` sorai nélkül: nincs cone step ray march), *No shot effects* (nincs `spire::Template`: a
  lövés semmit sem hoz létre), *Minimal* (mind, és árnyék sem). A szerkesztő a bemásolt fájlokat írja át
  (`ApplySpireVariant`, `editor/core/SampleGame`), és a HUD bal alsó sarkába kiírja a változat nevét.
- **Kijelölés Play és Pause módban: nincs.** A Play gomb megszünteti a kijelölést; sem az Outlinerben, sem a
  viewportban nem lehet kijelölni (a közben létrehozott entitás sem marad kijelölve). Stop után üres a kijelölés.

---

## 13. Szerver: app szolgáltatás és perzisztencia

**Állapot:** kész (M4).

### 13.1 Technológia

Node.js (pontosan rögzítve: `server/.node-version`, `package.json`, a Dockerfile-ok tagje és digestje; a CI
ellenőrzi), TypeScript, Fastify 5, EJS, `pg`. React és Angular nélkül; a böngészőkód kis TypeScript-modulok
(esbuild, `server/client/`). Oldalak: nyitóoldal, `/browser-check`, projektek, fiók, szerkesztő. Statikus fájlok COOP/COEP fejlécekkel.

### 13.2 Központi bejelentkezés

A Verteron nem tárol jelszót: az Installer `auth` modulja léptet be (jelszó és hitelesítő alkalmazás), csak meghívóval.
Terv és döntések: [design/CentralAuth.md](design/CentralAuth.md).

- `SignInService` (interfész; `HttpSignInService`): engedélyezési kód PKCE-vel, a munkamenet ellenőrzése, fiókok állapota.
  `SignInFlow`: a `/login` és az `/auth/callback` közötti aláírt, 10 perces süti (`state`, `code_verifier`, célcím).
- `SessionService`: a saját munkamenet a szolgáltatáséhoz tartozik (`auth_sid`); ha az utolsó válasz egy percnél régebbi,
  a következő kérés rákérdez. Kiesés alatt az utolsó jó válasz még 10 percig érvényes, utána 503 (`auth_unavailable`),
  a munkamenet megmarad. Hiba után 5 másodpercig, visszautasított titok után egy percig nem kérdez.
- `AccountService`: a személyt csak a központi azonosító jelöli (`user_identities`, `provider = installer`), az e-mail
  csak megjelenített adat. A korábbi, jelszavas fiókok (`provider = password`) projektjeit a tulajdonos veszi át az
  `/account` oldalon, vagy az üzemeltető (`src/admin.ts`).
- Az `AUTH_*` változók nélkül a nyilvános oldalak működnek, belépni nem lehet. Helyettesítő szolgáltatás a tesztekhez
  és a helyi futtatáshoz: `server/test/devAuth.ts` (a kiadott képben nincs benne).

### 13.3 Mentés

A teljes munkapéldány megváltoztathatatlan pillanatképe: egy **manifeszt** (útvonal → tartalom-hash, maga is
blob) és metaadatok (típus, motorverzió, időpont, címke). A fájlok blobként, hash szerint egyszer tárolódnak.
Típusok: `autosave` (1), `manual` (alapból legfeljebb 5, `VERTERON_MANUAL_SAVES`), `system` (1).

### 13.4 Adatmodell

```mermaid
erDiagram
    USERS ||--o{ USER_IDENTITIES : "signs in with"
    USERS ||--o{ SESSIONS : has
    USERS ||--o{ PROJECTS : owns
    USERS ||--o{ BLOB_GRANTS : uploaded
    PROJECTS ||--o{ PROJECT_SAVES : has
    PROJECTS ||--o{ UPLOAD_SESSIONS : has
    PROJECT_SAVES ||--o{ SAVE_BLOBS : lists
    BLOBS ||--o{ SAVE_BLOBS : "referenced by"
    BLOBS ||--o{ PROJECT_SAVES : "manifest of"
    BLOBS ||--o{ BLOB_GRANTS : "granted"
```

- Táblák: `users` (e-mail, név, kvóta), `user_identities` (szolgáltató, alany, titok-hash), `sessions` (csak a
  token SHA-256-ja, `auth_sid`, az utolsó ellenőrzés), `projects` (név, motorverzió), `blobs` (hex SHA-256, méret), `project_saves`,
  `save_blobs`, `blob_grants` (birtoklás igazolása, lejárattal), `upload_sessions`. Migrációk:
  `server/migrations/` (a `migrations.txt` az Installernek is); induláskor alkalmazva (advisory
  lock, fájlonként egy tranzakció).
- Időbélyegek `timestamptz`-ben (UTC, mikroszekundum), az API-ban ISO 8601 UTC.
- Blobok a kötetben (`objects/ab/cd/<sha256>`; ideiglenes fájl, hash írás közben, majd átnevezés). A
  szemétgyűjtés (15 percenként) és a regisztrálás egy zár alatt fut. A buildek csak memóriában élnek.

### 13.5 API

| Metódus | Útvonal | Leírás |
|---|---|---|
| `GET` | `/`, `/browser-check`, `/projects`, `/account`, `/editor/{id}` | oldalak |
| `GET` | `/login`, `/auth/callback` | a bejelentkező szolgáltatáshoz és vissza ([13.2](#132-központi-bejelentkezés)) |
| `POST` | `/logout`, `/account/old-projects`, `/projects`, `/projects/{id}/rename`, `/projects/{id}/delete`, `/projects/{id}/engine` | űrlapok (CSRF-tokennel) |
| `GET` | `/api/me`, `/api/limits`, `/api/engine/versions` | felhasználó (a CSRF-tokennel: a szerkesztő újbóli belépés után ezzel folytatja), korlátok, motorverziók |
| `GET`, `POST`, `DELETE` | `/api/projects[/{id}]` | projektek (más projektje: 404) |
| `PUT` | `/api/projects/{id}/engine` | motorverzió-váltás `{version, confirm}` ([16](#16-verziókezelés-és-kompatibilitás)); 409: `engine_confirm`, `engine_downgrade`, `engine_unavailable`, `engine_same` |
| `GET`, `POST` | `/api/projects/{id}/saves` | mentések listája; manuális mentés (409 `save_limit`, 409 `missing_blobs`) |
| `PUT` | `/api/projects/{id}/saves/autosave` | autosave |
| `GET`, `DELETE` | `/api/projects/{id}/saves/{saveId}[/manifest]` | manifeszt, törlés |
| `POST` | `/api/projects/{id}/blobs/missing` | hiányzó hash-ek (a nem igazolt blob is hiányzik) |
| `PUT`, `GET` | `/api/projects/{id}/blobs/{hash}` | kis blob feltöltése (≤ 8 MiB) és letöltése (csak a projekt mentéseiből) |
| `POST`, `PUT`, `GET`, `DELETE` | `/api/projects/{id}/uploads`, `/api/uploads/{id}[/chunks/{n} \| /complete]` | darabolt feltöltés |
| `POST`, `GET` | `/api/projects/{id}/builds`, `/api/builds/{id}[/module]` | fordítás ([11.3](#113-fordítási-folyamat)) |
| `GET` | `/healthz` | Installer egészség-ellenőrzés (`version` mező) |

### 13.6 A szerkesztő oldala és a híd

- A szerver a buildelt szerkesztő `index.html`-jét a `/editor-app/` alá írja át, és beilleszti a projekt
  adatait (`window.verteronProject`) és a hidat. Híd nélkül a szerkesztő demó módban indul (a
  projektfunkciók letiltva, magyarázattal, mintaprojekttel).
- Híd (C++ ↔ JS): a munkapéldány a MEMFS `/project` mappája (a legutóbbi mentésből töltve); a C++ kéréseket
  küld (`save`, `restore`, `import_files`, `workspace_*`, `open_code`, `export_zip`, …), és minden képkockában
  átveszi az eseményeket (`saved`, `upload`, `files_changed`, …). Az `upload` esemény a célútvonalat is
  hordozza (`path`, pl. `assets/rock.obj`): az Uploads panel kiírja, melyik projektmappába került a fájl.
- Exportnevek: *File > Export project* → `<név>-project.zip` (a szerkeszthető projekt), *File > Export game*
  → `<Game>-game.zip` (a hosztolható játék). A menüpont neve *File > Upload files...* (az `assets/` alá tölt).
- *Import project* a `/projects` oldalon (`server/client/projectImport.ts`): a böngésző olvassa a
  `-project.zip`-et (tárolt és deflate bejegyzések, CRC-ellenőrzés, `client/editor/unzip.ts`), elhagyja a
  rejtett fájlokat és az esetleges közös felső mappát, létrehozza a projektet, feltölti a szerver által nem
  ismert blobokat (nagyokat darabolva), egy kézi mentést készít, és megnyitja a szerkesztőt. Hibánál a
  félkész projektet törli. Egy `-game.zip`-et (benne `game.pak`) elutasít, mert az nem szerkeszthető.
  A szerkesztőben *File > Import project (.zip)...* a nyitott projekt fájljait cseréli a zip tartalmára:
  figyelmeztet, előbb kézi mentést készít („Before import”, a *Saves...* visszahozza), és ha az nem sikerül,
  semmit nem cserél; a cserét visszaállításként tölti újra, és autosave-ként menti.
- Betöltőképernyő: az animált SVG logó (`verteron-logo-dark-animated.svg`, előtöltve, `fetchpriority="high"`),
  éles minőségben és azonnal. A motor `main()`-je megvárja, hogy a logó betöltődjön és kirajzolódjon
  (legfeljebb 1,5 s), utána indul. A `main()` kb. fél másodpercig blokkolja a főszálat, az SVG-animáció
  ilyenkor egy pillanatra megállhat: ezt a felhasználó elfogadta (2027-01-02) a WebP-változat helyett
  (v0.8.1–0.8.9: két animált WebP, intro + ciklus; a letöltés előtt üres kép látszott, és az animáció
  akkor is megakadt). A WebP-fájlok és a *Loader logo* workflow megmaradt, a szerkesztő nem használja őket.
  `prefers-reduced-motion` mellett az SVG saját szabálya állítja meg a ciklust. Mérés: a szerkesztő URL-je `?trace=loader`-rel a
  konzolba írja az indulás idővonalát (letöltések, `preRun`, WASM kész, projektfájlok, első képkocka), a
  főszál long taskjait és a képkocka-kimaradásokat (ahol az animáció megállt).
- GPU-eszköz elvesztésekor a hibaoldal a böngésző okát is kiírja; ha utána nincs adapter, a böngésző
  GPU-folyamata összeomlott (újraindítás kell, a `chrome://gpu` *Log Messages* része mondja meg, miért).
- Helyi tesztkörnyezet (`local/`, 2027-01-02): a teljes alkalmazás a fejlesztő gépén, forrásból, Docker
  Compose-zal (`local/start.ps1` vagy `docker compose -f local/compose.yml up --build`, http://localhost:8080).
  A `local/Dockerfile` a hivatalos Emscripten image-ben fordítja a szerkesztőt és a lejátszót (BuildKit
  cache mount a build mappán, így kis változás után csak az érintett fájlok fordulnak), mellé a szerver,
  a bejelentkezés helyettesítője (`server/test/devAuth.ts`: bármely e-mail belép, az azonosító az e-mailből
  képzett, így újraindítás után is ugyanaz a fiók; a szerverrel közös hálózati névtérben, így a
  `localhost:2590` a böngészőnek és a szervernek is ugyanaz), PostgreSQL, és opcionálisan (`--profile
  compiler`) a kiadás saját fordító image-e. **Kiadásba nem kerül:** saját dockerignore-ja van
  (`local/Dockerfile.dockerignore`), a kiadási image-ek gyökér `.dockerignore`-ja a `local/`-ból semmit
  nem küld, a release workflow ellenőrzi, hogy az image-ben nincs `dist/test` és `local`. CI: `local=true`
  (nem része az `all`-nak).
- Telepítés: saját aldomain (`<subdomain>`), gyökérútvonal. Az opcionális `BASE_PATH` alútvonalas proxyhoz
  van, a telepítés nem használja.

---

## 14. Szerver: fordító szolgáltatás

Lásd [11.3](#113-fordítási-folyamat). Tervben: több párhuzamos fordító, felhasználónkénti korlát, napi
exportkvóta, és több (2) főverzió SDK-ja egy image-ben.

---

## 15. Biztonság

| Fenyegetés | Védelem |
|---|---|
| Rosszindulatú C++ fordításkor | forrásszabályzat, rögzített kapcsolók (`-nostdinc`), homokozó konténer (nincs hálózat, csak olvasható fájlrendszer, `cap_drop: ALL`, `no-new-privileges`, memória-, CPU- és folyamatkorlát) |
| Rosszindulatú WASM futáskor | importellenőrzés (csak a motor API-ja), a böngésző homokozója; egy projekt kódja csak a tulajdonosa szerkesztőjében fut |
| API | munkamenet-süti (`HttpOnly`, `Secure`, `SameSite=Lax`, az adatbázisban csak a hash), CSRF-token, idegen `Origin` → 403, rate limiting a bejelentkezésen, más projektje 404 |
| Blobok kitalálása | birtoklás igazolása (`blob_grants`, 24 óra), a `missing` a nem igazolt blobot hiányzónak mondja, letölteni csak a projekt mentéseiből lehet |
| Feltöltések | méret- és kvótakorlát, hash-ellenőrzés írás közben |
| Oldalak | COOP/COEP/CORP, szigorú CSP (a szerkesztő kivételével), `nosniff`, átirányítás csak saját útvonalra |
| Belső fordító | csak a belső hálózaton, közös titokkal; az adatbázis címét és az auth titkát nem kapja meg |
| Idegen fiók projektjei | személyazonosító csak a központi `id`; régi fiók átvétele csak az üzemeltető által megadott címmel vagy a régi jelszóval |
| Belépés más nevében | a `state` a böngésző aláírt sütijéhez kötött, PKCE, egyszer használható kód |

---

## 16. Verziókezelés és kompatibilitás

- SemVer: patch = javítás, minor = új API (a régi `[[deprecated]]`), major = törés, ha a hatékonyság
  megkívánja. Hatókör: az SDK forrás-API-ja és modul-ABI-ja (csak bővül), a motor shader-könyvtára, a
  fájlformátumok (verziószámmal, tűrő olvasással).
- Az SDK-nak saját verziója van; a motor kiadási jegyzete mondja meg, melyik SDK tartozik hozzá.
- Minden kiadás (motor és SDK) kísérleti, kivéve amelyet a felhasználó kifejezetten stabilként kér (a v1.0.0
  után is): a GitHub-kiadás címe „(experimental)” végződést, a jegyzete figyelmeztetést kap
  (`deploy/experimental-notice.md`, a két kiadási workflow teszi hozzá); a stabilként kért tagek a
  `deploy/stable-releases.txt`-ben állnak. A GitHub pre-release jelzőjét ez nem állítja, mert az Installer
  frissítéskeresése és alapértelmezett telepítése csak a jelző nélküli kiadásokat látja. Az első stabil verzió
  a v1.0.0 lesz.
- A projekt rögzíti a motorverzióját (`projects.engine_version`). A Projects oldal menüjében a „Change engine
  version” modál a szerveren hosztolt verziók közül választ (ma egy: a telepített build;
  `EngineVersionService`). Kompatibilis frissítés (azonos major, 1.0 alatt azonos minor) azonnali; törő
  frissítés megerősítést kér, és előtte a legutóbbi mentést rendszermentésként (`system`) megőrzi; régebbi
  motorra váltás nem automatikus (hibaüzenet a modálban: új projekt a régi motoron, fájlok átmásolása).
- Tervben: láncolt fájlformátum-migráció a törő frissítéskor; két hosztolt főverzió. A régi SDK-k a
  release-ekben maradnak.

---

## 17. Build, CI, kiadás, telepítés

| Workflow | Tartalom |
|---|---|
| `ci.yml` (csak kézi indítás, részenként választható: `docs/WORKLOG.md`) | **Native (GCC, no GPU)**; **Native (ASan + UBSan, leak check)**; **Server** (típusellenőrzés, build, tesztek memória- és PostgreSQL-tárolóval, a Node- és Emscripten-rögzítés ellenőrzése); **Website** (a weboldal oldalai headless Chrome-ban, képek); **Web** (WASM build, tesztek Node alatt, valódi em++ fordítóteszt, headless Chrome: runtime-képek, szerkesztő-önteszt, projekt mentés/betöltés, játékkód végpontig, export); **Compiler image** (build + smoke teszt) |
| `release.yml` (tag `vX.Y.Z`) | build, teszt, az image indítása és a `/healthz` verzió ellenőrzése, GitHub release a `deploy/release-notes.md`-ből: `deploy.json`, `docker-compose.deploy.yml`, `image.tar.gz`, `image-compiler.tar.gz`, `auth-theme.tar.gz`, `migrations.txt`, `SHA256SUMS` |
| `sdk-release.yml` (tag `sdk-vX.Y.Z`) | lejátszó build, SDK-csomag, smoke teszt, `verteron-sdk-X.Y.Z.tar.gz` / `.zip` |

Telepítés: Installer ≥ 1.3.0 és `auth` modul ≥ 1.3.0, `deploy/deploy.json` (`schemaVersion: 3`; két image, opcionális
`compiler` szolgáltatás, `database` és `auth` modul, port 2580, a verzió a `/healthz` válaszából). Az adatok bind mountokban vannak a
telepítési mappában (`kind: bind`, `${DATA_DIR}` = `<telepítés>/shared/data`): `blobs` és mentés nélküli
`compile_cache`; névvel ellátott Docker-kötetet az Installer 0.6 nem enged. Mindkét szolgáltatás az
Installer felhasználójaként fut (`user: "${APP_UID}:${APP_GID}"`), hogy írhassa ezeket; a 0.7.1 előtti
telepítések kötetének tartalmát az Installer frissítéskor egyszer átmásolja. A `compiler` csak a belső hálózaton van, a `db` és az `auth` hálózathoz csak az `app` csatlakozik.

---

## 18. Játékexport és saját hosztolás

**Állapot:** kész (M6).

*File > Export game (.zip)*: a C++ a jelenetet a munkapéldányba írja, a híd letölti a lejátszót
(`/player-app/`), és a böngészőben állítja össze a ZIP-et (`server/src/export/gamePackage.ts`, a `vt export`
is ezt használja):

```
<Game>/index.html, index.js, index.wasm, brand/   the player
<Game>/game.pak      project.json + scenes/ + assets/ + build/game.wasm (no sources)
<Game>/HOSTING.md    requirements, nginx / Apache / Caddy / Netlify examples
<Game>/serve.py      local test server with COOP/COEP
```

- `game.pak` (`engine/asset/GamePackage.h`): `VTPAK001`, ellenőrzött fájltábla (biztonságos relatív utak,
  határok, duplikátumok), majd az adatok. `project.json` (`verteron.game` v1): név, jelenet, modul, verzió.
- Lejátszó (`runtime/PlayerApp`): letölti és kibontja a csomagot, importálja az asseteket, a háttérben minden
  szálra betölti a modult, majd a jelenetet, és az aktív `Camera`-ból rajzol. Csomag nélkül a motor demóját
  mutatja (rögzített lépés, CI-képek).
- Hosztolás: HTTPS (vagy localhost), `Cross-Origin-Opener-Policy: same-origin`,
  `Cross-Origin-Embedder-Policy: require-corp`, `application/wasm`. A GitHub Pages nem küld saját fejlécet.
  WebGPU nélkül hibaoldal útmutatóval.

---

## 19. Tesztelés

| Csomag | Lefedettség |
|---|---|
| `tests_core` (natív, ASan, WASM/Node) | memória, ECS, reflexió, JSON, szerializálás, assetek, preprocesszor, jelenet, görbék és felületek; a WASM-futásban a modulbetöltő és a játékkód valódi oldalmodulokkal |
| `tests_editor` | parancsok, visszavonás, Play/Stop, kamera, gizmó, a teljes felület fej nélkül, geometriaszerkesztés, fájlkezelő, maximalizálás |
| Szerver (`node --test`) | API, hitelesítés, mentések, blobok, feltöltések, szemétgyűjtés, forrásszabályzat, `game.pak`, böngésző-ellenőrzés; a tárolók szerződéstesztjei memórián és PostgreSQL-en |
| CI a böngészőben | GPU-önellenőrzések (kúptérkép, görbe- és felületkiértékelés a CPU-referenciával), culling-számok, képernyőképek, végponttól végpontig futó forgatókönyvek |
| SDK | `sdk/smoke.sh` (new, build, gyorsítótár, hibahely, forrásszabályok, CMake, export) |

Tervben: tartós (soak) tesztek memória-platóra, GPU-referenciaképek.

---

## 20. Ütemterv

| Mérföldkő | Tartalom | Állapot |
|---|---|---|
| M0 — Váz | CMake, CI, platform, WebGPU, fő ciklus | kész |
| M1 — Mag | memória, job system, ECS, reflexió, assetek, modulbetöltő prototípus | kész |
| M2 — GPU-jelenet és renderer | GPU-jelenet, culling, indirect draw, Blinn-Phong, árnyékok, preprocesszor, cone step mapping | kész |
| M3 — Szerkesztő | panelek, téma, viewport, gizmók, undo, Play mód, ritkítás | kész |
| M4 — Perzisztencia | szerver, hitelesítés, mentések, feltöltés, munkamappa, Monaco | kész (kézi böngészős ellenőrzés hátra) |
| M5 — Játékkód | SDK, fordító, modulbetöltő, hot reload | kész (kézi ellenőrzés hátra) |
| M6 — Export és telepítés | lejátszó, export, release-folyamat | kiadva (v0.1.0); első telepítés hátra |
| M7 — Haladó geometria | görbék és felületek (v0.2.0), javítások (v0.2.1), paraméterezés (v0.2.2) | kész |
| M8 — Játékfunkciók | fizika (Jolt), kulcskockás animáció (az OBJ marad, csontváz később), játék UI alapeszközei, billentyűzet- és egérbemenet a játékkódnak, egyszerű GPU-részecskék; utána az 1.0.0 kiadás, amellyel már kész játék készíthető | kész: fizika, animáció, a játék UI alapjai, billentyűzet-/egérbemenet, egyszerű GPU-részecskék (az 1.0.0 kiadás előtt) |
| M9 — GPU-szimulációk | részecskék, ruha, puha testek, csatolás a Jolttal | tervben |
| M10 — Gyűjtőhely (később több részre bontjuk) | beállítható skybox (cubemap vagy procedurális égbolt a jelenet beállításaiban, a háttér és az ambient fény
forrása); material szerkesztő (a materialok szerkesztése saját panelen, élő előnézettel, a jelenetfájltól
független materialfájlokkal); a játékkód további szolgáltatásai: tartós tárolás (beállítások, mentett állás), hang, karaktervezérlő a merev testekhez (a
forgászár kész), átfedés- és alakzatlekérdezések (gömb, doboz), számformázó szövegsegéd (a modulnak nincs `printf`-je); 2D mód ([7.7](#77-2d-út-utófeldolgozás)): 2D jelenet és ortografikus szerkesztőnézet, instanced sprite-ok, atlaszok, tilemap, 2D fizika; a játék UI érintés- és gamepad-vezérlése ([10](#10-játék-ui-rendszer)); CBT adaptív tesszeláció ([6.3](#63-adaptív-tesszeláció-concurrent-binary-tree-cbt)) a tesszelációs shaderfokozatok compute-os modelljével; SolidMesh ([8.8](#88-solidmesh)) és compute-os szerkesztőműveletei, CBT + SolidMesh szomszédsági buffer; a görbék és felületek további feladatai ([22](#22-fejlesztési-lehetőségek)): kísérleti reprezentációk, trimmelt NURBS, G1/G2 illesztés, sor- és oszlopbeszúrás, felület görbékből (loft, Coons), görbeimport, legkisebb négyzetes fokszámcsökkentés, kontrollpontok sor- és dobozkijelölése | tervben, előtte megbeszélés |

Cél: az M8 után alapfunkciókkal kiadható **1.0.0**; utána finomítás. Az M9 és az M10 az 1.0 után jön.

---

## 21. Nyitott kérdések és kockázatok

| # | Téma | Állapot |
|---|---|---|
| R1 | Saját modulbetöltő | megoldva (M1–M5, [11.4](#114-saját-modulbetöltő-szivárgásmentes-hot-reload)) |
| R2 | SolidMesh nagy hálózatokon, nyitott hálók, GPU-s műveletek | megbeszélés és prototípus az M10 előtt |
| R3 | CBT + SolidMesh szomszédsági buffer | prototípus az M10-ben |
| R4 | GPU-szimulációk csatolása a Jolttal | kutatás az M8–M9 között |
| K1 | A vertexbuffer `Storage` használata minden meshre | eddig nem okozott gondot; ha mérés szerint lassít, külön procedurális pool |
| K2 | A felületek rögzített rácsfelbontása | asset-szintű `resolution`; a valódi megoldás a CBT (M10) |
| K3 | Sok kontrollpont kijelölése zsúfolt | csak a kijelölt entitás pontjai látszanak; sor- és dobozkijelölés az M10-ben |

---

## 22. Fejlesztési lehetőségek

- Mobil böngészők; WebGL2 tartalék; teljes Firefox- és Safari-támogatás; natív segédprogram a
  fájlszinkronhoz; node-alapú vizuális szerkesztő.
- OAuth-bejelentkezés (GitHub, Google); saját szerkesztőpanelek a játékmodulokból; microfacet és PBR árnyalás.
- **CSM és tesszeláció dinamikus váltása:** távol tesszeláció (CBT), közel cone step mapping vagy más
  ray marching.
- Képkockánkénti feltöltési ring a `queue.writeBuffer` helyett, ha mérés szerint az a szűk keresztmetszet.
- Az Installer ne töltse le újra a változatlan (azonos digestű) image-et.
- Hálózati többjátékos mód; közös, valós idejű szerkesztés; fordítás a kliensen.
- **Név szerinti lekérdezések feloldása kiadáskor:** a `vt::FindMesh` / `vt::FindMaterial` (és hasonlóan a
  `FindCurve`, `FindAnimation`, `Action`) futás közben, név szerint keres, ami költséges és a kiadott játékban
  fölösleges. Exportkor egy előfeldolgozó lépés (a fordító előtt a forrásban, vagy a modul betöltésekor egy
  névtáblával) a konstans neveket a csomag assetjeinek azonnali azonosítóira cseréli; a játékkód név szerinti
  hívásai a szerkesztőben változatlanul működnek, a hiányzó név pedig már exportkor hibát ad.
- **Bemeneti akciók használatának felderítése:** az Input panel ma a forrásokban az akció nevével egyező
  sztringliterálokat számolja ([11.6](#116-bemenet-billentyűzet-és-egér)). Kifinomultabb szkenner: C++-elemzés
  (pl. a fordító AST-je alapján) csak a valódi `Action(...)` hívásokra és a nevet továbbadó konstansokra,
  a futás közben összerakott nevek jelzése, a naplóüzenetek és egyéb azonos szövegek kiszűrése.
- **Implicit formák SDF-ekkel:** előjeles távolságmezőkből (primitívek, sima unió, metszet, különbség,
  ismétlés) álló alakzatok ray marchinggal, sugárkövetéses árnyékkal és ambient occlusionnel. Kritikus a
  helyes mélység: a fragment shader a megtalált felületi pont mélységét írja (`frag_depth`, ugyanazzal a
  fordított/normál Z-konvencióval és vetítéssel, mint a raszterizált geometria), hogy a háromszöghálókkal,
  a részecskékkel, a görbékkel és az árnyéktérképekkel kölcsönösen helyesen takarják egymást; a
  befoglaló proxy-geometria (doboz) korai mélységtesztje csak konzervatív lehet (a valódi felület a proxy
  mögött van), az árnyéktérképbe is a ray marching mélysége kerül, és a mélységpiramis (HZB) is ezt látja.
  A fizikának SDF-ütköző (Jolt egyedi alakzat vagy kiértékelt háló).
- **Térfelosztás az ütközésvizsgálathoz:** a GPU-szimulációknak (M9: részecske–jelenet, ruha, puha testek)
  és a sok kis test közötti saját lekérdezéseknek egyenletes rács / térbeli hash, rendezett Morton-kódok,
  dinamikus BVH (LBVH a GPU-n) vagy laza octree; a Jolt broadphase-ével összehangolva, hogy egy test ne
  legyen két rendszerben eltérő helyen.
- **Befoglaló geometriák:** a mai gömbök és AABB-k mellett OBB, k-DOP, kapszula és konvex burok a cullinghoz,
  a kijelöléshez, a fizikai proxykhoz és a fenti térfelosztáshoz; hierarchikus befoglalás (BVH) a nagy
  hálókon belül is (gyors pontos kijelölés, sugárkövetés).
- **Görbék és felületek** (az M10 jelöltjei, megbeszélendő):
  - kísérleti reprezentációk: T-spline; Newton-forma; PH-görbék (polinomiális ívhossz, racionális offset);
    klotoid (utak, sínek átmenetívei); THB-, LR- és PHT-splineok; subdivision felületek (Catmull–Clark,
    Loop); háromszög alapú Bézier- és Gregory-foltok; Coons- és Gordon-felületek; blossoming; implicit és
    SDF-felületek;
  - trimmelt NURBS, foltok közötti G1/G2 illesztés, sor- és oszlopbeszúrás felületen, görbeimport (SVG, IGES,
    STEP), pontosabb (legkisebb négyzetes) fokszámcsökkentés;
  - a SolidMesh zárt felületre vonatkozó megszorításának feloldása ([8.8](#88-solidmesh)).

---

## 23. Megfeleltetés a thesis architektúrájával

| Thesis | Verteron |
|---|---|
| `IGraphicsApp` + `MyApp` | `IApplication` + `EditorApp` / `PlayerApp` |
| `CommandQueue` / `ICommand` | megmaradt, aréna-foglalással; + `IUndoableCommand` |
| `SceneManager` + `ISceneObject` | ECS + GPU-n tárolt jelenet |
| `OpenGLRendererVisitor` | `SceneRenderer` + GPU-vezérelt rajzolás |
| `ImGuiVisitor` | reflexió-alapú Details panel, `IEditorPanel` |
| `ShaderManager` + GLSL modulok | WGSL preprocesszor, `ShaderCompiler` forrástérképpel |
| `RayMarchedModel`, `ConeStepMapping`, `LinearSearch` | anyagszintű `reliefMode`, WGSL modulok |
| `ConemapGenerator` | compute shader importáláskor, CPU-referenciával |
| SSBO-s debug | Viewport debug-nézetek, aszinkron visszaolvasás |
| tinyobjloader | OBJ/MTL importáló |
| *Geommod* görbék és felületek | `engine/geometry/curves` + `engine/shaders/geometry` ([8](#8-geometria-görbék-felületek-solidmesh)) |
