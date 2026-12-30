# Verteron Engine — Architektúraterv

> Állapot: **2.2 tervezet**, 2026-12-27
> Kapcsolódó dokumentumok:
> [WebGPU_vs_WebGL2.md](WebGPU_vs_WebGL2.md) (technológiaválasztás) ·
> [Installer_FeatureRequest.md](Installer_FeatureRequest.md) (telepítés)
> Referencia: `reference/ConeStepMapping_thesis` (a továbbiakban: *thesis*), `reference/Geommod_Beadendo_2` (*Geommod*)
> Nyelv: ez a terv magyar. A dokumentáció, a kódkommentek, az alkalmazás felülete, valamint a mappák és fájlok
> nevei **angolok**. Diagramok: Mermaid.

### Változások a 2.1 tervezethez képest (2.2)

- Fizika: a **Jolt marad** a merevtest-szimuláció backendje; a GPU-alapú modulok **kiegészítik** (részecskék, ruha,
  tömeges szimulációk), nem helyettesítik. Az `IPhysicsWorld` továbbra is cserélhető.
- Fejlesztői környezet: a natív build GPU nélkül (Dawn nélkül) is fordul; a WebGPU-kód a WASM buildben fut ([4.3](#43-fejlesztői-környezet)).

### Változások a 2. tervezethez képest (2.1)

- A CSM és a tesszeláció dinamikus váltása **fejlesztési lehetőség** lett, fordított iránnyal: távol tesszeláció, közel ray marching.
- Új: **töredezettség-kezelés** ([5.2.1](#521-töredezettség-kezelése)).
- Az SDK **saját release-sorozatban** (`sdk-vX.Y.Z` tagek) jelenik meg; az Installer nem tud róla.
- Telepítés: Installer ≥ 0.4.0, `deploy.json` `schemaVersion: 2`.

### Változások az 1. tervezethez képest

- A renderelés ritkítása **csak a szerkesztőre** vonatkozik; a kész játék minden képkockát teljesen renderel.
- **GPU-first:** a CPU-n csak a vezérlés fut, minden más (fizika, culling, tesszeláció, transzformációk) GPU-n,
  compute shaderben ([6. fejezet](#6-gpu-n-futó-rendszerek)).
- Új: **SolidMesh** geometria-reprezentáció, **CBT adaptív tesszeláció**, **cone step mapping**, Geommod-görbék és -felületek.
- **OBJ** az alapértelmezett modellformátum; külön **feltöltő modul** (dropzone, folyamatjelzők).
- **Blinn-Phong** árnyalás cserélhető árnyalási modell mögött.
- Szigorú **memóriakezelési szabályok** és **saját modulbetöltő** a `dlclose` helyett (nincs szivárgás).
- **SOLID és tervezési minták** fejezet; bővíthető szerkesztőpanelek.
- **Autosave** és korlátozott számú manuális mentés; teljes projektexport.
- Az SDK **GitHub release-ben** is megjelenik (a motor független az online szerkesztőtől) — 2.1-ben pontosítva.
- Szerver: Node.js + TypeScript + EJS (React és Angular nélkül); cserélhető hitelesítési modul.
- A hang és a mobil platform fejlesztési lehetőség; 2 hosztolt főverzió.

---

## Tartalom

1. [Célok, nem-célok, alapelvek](#1-célok-nem-célok-alapelvek)
2. [Tervezési elvek és minták](#2-tervezési-elvek-és-minták)
3. [Rendszeráttekintés](#3-rendszeráttekintés)
4. [Kódbázis, build célok, SDK](#4-kódbázis-build-célok-sdk)
5. [Motor mag](#5-motor-mag)
6. [GPU-n futó rendszerek](#6-gpu-n-futó-rendszerek)
7. [Renderer](#7-renderer)
8. [Geometria: SolidMesh, görbék, felületek](#8-geometria-solidmesh-görbék-felületek)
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
21. [Nyitott döntések és kutatási kockázatok](#21-nyitott-döntések-és-kutatási-kockázatok)
22. [Fejlesztési lehetőségek](#22-fejlesztési-lehetőségek)
23. [Megfeleltetés a thesis architektúrájával](#23-megfeleltetés-a-thesis-architektúrájával)

---

## 1. Célok, nem-célok, alapelvek

### Célok

- Webes 2D és 3D játékmotor és szerkesztő; a játéklogika **C++**, a shaderek **WGSL**.
- **A teljesítmény az első szempont**; ahol a kompatibilitással ütközik, új főverzió jelzi a törést.
- **Korszerű, akár kísérleti technológiák:** WebGPU compute, GPU-vezérelt rajzolás, CBT tesszeláció,
  SolidMesh, cone step mapping.
- **Kliensoldali működés:** a böngészőben fut a renderelés, a szimuláció, az asset-importálás és a szerkesztés.
  A szerveren csak a perzisztencia és a C++ fordítás (feladatsorból, korlátozott párhuzamossággal).
- A motor **az online szerkesztőtől függetlenül is használható** (SDK a GitHub release-ekben).
- Kódszerkesztés a **natív IDE-ben** (File System Access API), mellette mindig elérhető a minimalista Monaco.
- UE5-szerű elrendezésű, **bővíthető** szerkesztőfelület (ImGui), saját Verteron arculattal ([design/VisualDesign.md](design/VisualDesign.md)).
- Telepítés az Installerrel, a közös Postgres konténer használatával.

### Nem-célok (első körben)

Hang, mobil böngészők, node-alapú szerkesztő, WebGL2 fallback, teljes Firefox/Safari támogatás, natív
segédprogram, hálózati többjátékos mód, a kész játékok hosztolása ([22. fejezet](#22-fejlesztési-lehetőségek)).

### Alapelvek

| Elv | Jelentés |
|---|---|
| **GPU-first** | A CPU vezérel (bemenet, játéklogika, ütemezés, parancsrögzítés); a tömeges számítás a GPU-n fut. |
| **Adatorientáltság** | A sokszor futó kódrészeken az adat tömbökben, egymás után van a memóriában (ECS chunkok, GPU storage bufferek). |
| **Nincs szivárgás, végtelen futás** | Minden memóriát a saját kódunk szabadít fel; nem számítunk magasabb rendű rendszerre ([5.2](#52-memóriakezelés-és-a-végtelen-futás-szabályai)). |
| **Explicit állapotváltozás** | Minden módosítás a parancssoron keresztül, meghatározott ponton történik. |
| **Aszinkron mindenhol** | Nincs blokkoló I/O; a GPU-eredmények visszaolvasása is aszinkron. |
| **Stabil homlokzatok** | Felhasználói SDK, fizika, hitelesítés, tárolás: stabil interfész, cserélhető implementáció. |
| **SOLID** | A teljes projektre vonatkozik ([2. fejezet](#2-tervezési-elvek-és-minták)). |
| **Lusta munka csak a szerkesztőben** | A szerkesztő kihagyja a változatlan képkockákat; **a kész játék soha**. |
| **Egy kód, két platform** | Ugyanaz a C++ fordul WASM-ra és natívra (Dawn: fejlesztés, tesztek, RenderDoc). |

---

## 2. Tervezési elvek és minták

### 2.1 SOLID a gyakorlatban

| Elv | Alkalmazás a projektben |
|---|---|
| **S** — egy felelősség | Egy osztály egy dolgot csinál: például az `AssetImporter` importál, az `AssetCache` gyorsítótáraz, az `AssetUploader` feltölt. A thesis `MyApp`-ja szétbomlik `EngineApp`, `EditorApp`, `RuntimeApp` és szolgáltatások halmazára. |
| **O** — nyitott/zárt | Bővítés regisztrációval, a meglévő kód módosítása nélkül: szerkesztőpanelek, asset-importálók, komponensek, árnyalási modellek, hitelesítési szolgáltatók. |
| **L** — Liskov | Az interfészek mögötti implementációk felcserélhetők (`IPhysicsWorld`: Jolt vagy GPU; `IAuthProvider`: jelszó vagy OAuth); a viselkedési szerződést tesztek rögzítik, és minden implementáció ugyanazokon a teszteken fut. |
| **I** — interfész-szétválasztás | Kicsi, célzott interfészek (`ICommandQueue` csak `Push`; az `IReadOnlyAssetDb` és a `IAssetDb` külön). |
| **D** — függőség-megfordítás | Konstruktoros függőséginjektálás interfészekkel (a thesis `ImGuiVisitor(ICommandQueue*)` mintája); a konkrét összeállítás egy helyen, a kompozíciós gyökérben (`EditorApp::Compose()`) történik. |

### 2.2 Mintakatalógus

| Minta | Hol |
|---|---|
| **Homlokzat (Facade)** | `vt::` SDK (a felhasználói kód egyetlen belépési pontja), `IPhysicsWorld`, `EditorContext` (szolgáltatások a panelek felé), `Renderer` (a render graph elrejtése) |
| **Pehelysúly (Flyweight)** | A meshek, anyagok, textúrák és shaderek megosztott, megváltoztathatatlan adatok; a példányok csak handle-t és saját transzformációt tárolnak. Betűtípus-glyph-atlasz, pipeline-cache. |
| **Parancs + parancssor (Command)** | `CommandQueue` (késleltetett módosítások), `IUndoableCommand` (visszavonás) |
| **Stratégia (Strategy)** | árnyalási modell, fizikai backend, hitelesítési szolgáltató, tárolási backend, változásfigyelő (`FileSystemObserver` vagy polling) |
| **Megfigyelő (Observer) / eseménybusz** | kijelölés-változás, asset újratöltése, build-értesítések, fájlváltozások |
| **Regisztráció és gyár (Registry, Factory)** | `PanelRegistry`, `ImporterRegistry`, `ComponentRegistry`, `ShadingModelRegistry` |
| **Objektumkészlet (Object Pool)** | komponens-chunkok, GPU-erőforrás-leírók, parancsok (képkocka-aréna) |
| **Handle/Body** | generációs handle-ök minden motorobjektumra |
| **Állapotgép (State)** | asset-életciklus, munkamappa-szinkron, build-életciklus, szerkesztőmódok |
| **Adapter** | platformréteg (web: `html5.h`, natív: SDL3), WebGPU-burkoló |
| **Repository** | szerveroldali adatelérés (SQL a repository osztályokban, nem a kezelőkben) |
| **Látogató (Visitor)** | reflexió-alapú bejárás: szerializálás, inspector, migráció |
| **Sablonmetódus (Template Method)** | importálók közös folyamata (validálás → dekódolás → konvertálás → mentés) |

---

## 3. Rendszeráttekintés

```mermaid
flowchart LR
    subgraph Dev["Developer machine"]
        IDE["Native IDE"]
        WS[("Local workspace<br/>src/ shaders/ scenes/ assets/")]
        subgraph Browser["Chromium"]
            ED["Editor<br/>editor.wasm + ImGui"]
            MON["Monaco (lazy)<br/>syntax highlight only"]
            UPL["Upload module<br/>dropzone, progress"]
            PIE["Play in editor<br/>user game module"]
        end
    end

    subgraph GH["GitHub Releases"]
        SDK[("verteron-sdk-X.Y.Z<br/>headers, libs, tools")]
        IMGS[("Docker images<br/>deploy assets")]
    end

    subgraph Server["Server (Docker)"]
        APACHE["Apache :443"]
        APP["app<br/>Node.js + TS + EJS<br/>static client + REST API"]
        COMP["compiler<br/>emsdk + SDKs"]
        PG[("shared Postgres")]
        VOL[("blobs volume")]
    end

    IDE <--> WS
    WS <-- "File System Access API" --> ED
    ED --- MON
    ED --- UPL
    ED --- PIE
    ED <-- "HTTPS" --> APACHE --> APP
    APP <--> PG
    APP <--> VOL
    COMP <-- "internal network" --> APP
    SDK -. "same artifact" .-> COMP
    SDK -. "offline builds" .-> Dev
    IMGS -. "Installer" .-> Server
```

| Komponens | Felelősség |
|---|---|
| Szerkesztő (böngésző) | renderelés, szimuláció, szerkesztés, importálás, feltöltés, munkamappa szinkron, autosave, hot reload |
| `app` | kliens és EJS oldalak kiszolgálása, hitelesítés, projektek, mentések, blobok, fordítási sor, `/healthz` |
| `compiler` | nem megbízható C++ fordítása WASM-ra, homokozóban |
| Postgres | metaadatok, mentések, feladatsor |
| GitHub Releases | SDK (offline fejlesztéshez és a fordító image-hez), telepítési assetek |

---

## 4. Kódbázis, build célok, SDK

### 4.1 Repó szerkezet

```
verteron-engine/
├── engine/
│   ├── core/                 # memory, containers, math, logging, jobs, reflection
│   ├── platform/             # web (emscripten html5) and native (SDL3) adapters
│   ├── ecs/                  # archetype ECS
│   ├── gpu/                  # thin WebGPU layer: pools, pipeline cache, uploads, deferred destruction
│   ├── gpu_scene/            # GPU-resident scene, transform propagation, culling
│   ├── geometry/             # SolidMesh, curves and surfaces, CBT tessellation
│   ├── physics/              # IPhysicsWorld facade + backends (jolt/, gpu/)
│   ├── render/               # render graph, shading models, lights, shadows, relief mapping
│   ├── shader/               # WGSL preprocessor
│   ├── asset/                # asset database, importers, loading
│   ├── scene/                # hierarchy, camera, serialization
│   ├── ui/                   # in-game UI
│   ├── script/               # user module loader, hot reload
│   └── shaders/              # engine WGSL library (subfolders allowed)
│       ├── common/
│       ├── shading/          # blinn_phong.wgsl, (later) ggx.wgsl
│       ├── relief/           # cone_step.wgsl, linear_search.wgsl
│       ├── culling/
│       ├── tessellation/     # cbt_*.wgsl
│       └── physics/
├── sdk/include/verteron/     # public user-facing API (stable facade)
├── editor/                   # ImGui editor, panels, workspace sync, upload, autosave
├── runtime/                  # game launcher (no editor code)
├── web/                      # HTML/JS shell, Monaco bridge, File System Access glue
├── server/
│   ├── app/                  # Fastify + EJS, REST API
│   └── compiler/             # compile worker, sanitizer, import validator
├── tools/                    # CLI: wgsl preprocessor, asset baker, vt (build/export)
├── tests/
├── docker/
├── deploy/                   # deploy.json, docker-compose.deploy.yml
├── docs/
└── reference/                # reference repos (not built, git-ignored)
```

### 4.2 Build célok

| Cél | Tartalom | Megjegyzés |
|---|---|---|
| `engine_lib` | motor, statikus könyvtár (WASM + natív) | minden más erre épül |
| `editor` | `engine_lib` + ImGui + szerkesztő | a felhasználói modult a saját modulbetöltő tölti be ([11.4](#114-saját-modulbetöltő-szivárgásmentes-hot-reload)) |
| `runtime` | `engine_lib` + lejátszó | exportált játékok (`game.pak`) és a demó; a játékkódot a modulbetöltő tölti be (18. fejezet); ImGui és szerkesztőkód nélkül |
| `sdk` | publikus headerek, előfordított könyvtárak, PCH, eszközök, CMake csomag | GitHub release-asset |
| `tools` | `vt` CLI, shader-preprocesszor, asset-baker | natív; az SDK része |

### 4.3 Fejlesztői környezet

- A fejlesztőszerveren (2 mag, 3 GB RAM, nincs dedikált GPU) a Dawn natív buildje nem reális. A **natív build**
  ezért kapcsolható: `VT_NATIVE_GPU=OFF` (alapértelmezés) esetén csak a GPU-független rész fordul (core, ECS,
  asset-feldolgozás, tesztek).
- A WebGPU-kód a **WASM buildben** fordul és fut (`emcmake`); a futtatás Chromiumban történik.
- A `VT_NATIVE_GPU=ON` (Dawn) build erősebb gépen vagy a CI-ban használható.

### 4.4 SDK kiadás a GitHub release-ekben

Az SDK **saját release-sorozatban** jelenik meg, a szerkesztő telepítési release-eitől elkülönítve:

| Release-sorozat | Tag | Tartalom | Kinek |
|---|---|---|---|
| Szerkesztő (teljes rendszer) | `vX.Y.Z` | Installer-assetek (`deploy.json`, compose, image-ek, `migrations.txt`, `SHA256SUMS`) | Installer |
| SDK | `sdk-vX.Y.Z` | `verteron-sdk-X.Y.Z.tar.gz` + `SHA256SUMS` | fejlesztők, `compiler` image |

- Az Installer csak a SemVer formájú tageket veszi figyelembe (`^v?MAJOR.MINOR.PATCH…`), az `sdk-v…` tagű
  release-eket figyelmen kívül hagyja (ellenőrizve a 0.4.0 kódjában), így a két sorozat nem zavarja egymást.
- A release-ek tagekhez kötődnek, nem branch-ekhez. Egy külön `sdk` branch lehetséges, de nem szükséges:
  a két sorozat ugyanarról a commitról is kiadható, és a szerkesztő `vX.Y.Z` kiadása mindig egy
  meglévő `sdk-vX.Y.Z` kiadásra épül (azonos verziószám).

Az SDK-csomag tartalma:

```
verteron-sdk-X.Y.Z.tar.gz
├── include/verteron/          # public headers
├── lib/wasm32/                # engine_lib.a, runtime objects, prebuilt PCH
├── shaders/                   # engine WGSL library
├── cmake/VerteronConfig.cmake # find_package(Verteron X.Y)
├── toolchain/emsdk-version    # pinned Emscripten version
├── runtime/                   # HTML/JS launcher template
├── bin/vt                     # CLI: vt new | vt build | vt export | vt serve
└── LICENSE, CHANGELOG.md
```

- **Offline munkafolyamat** (szerkesztő és szerver nélkül):
  `vt new MyGame` → kód és assetek → `vt build` (helyi emsdk-val) → `vt serve` → `vt export`.
- A `compiler` image **ugyanazt** az SDK-csomagot telepíti, így az online és az offline fordítás azonos.
- A `compiler` image build közben a megfelelő `sdk-vX.Y.Z` release-ből tölti le az SDK-t (nem a szerveren, futás közben).

---

## 5. Motor mag

### 5.1 Platform réteg és fő ciklus

| Platform | Ablak, bemenet | GPU |
|---|---|---|
| Web | `emscripten/html5.h` (adapter) | emdawnwebgpu |
| Natív | SDL3 (adapter) | Dawn (Vulkan / D3D12 / Metal) |

A ciklust a `requestAnimationFrame` hajtja. **A játék minden képkockában teljes munkát végez**; a kihagyás
csak a szerkesztő képessége ([12.6](#126-renderelés-ritkítása-csak-a-szerkesztőben)).

```mermaid
sequenceDiagram
    autonumber
    participant B as Browser (rAF)
    participant CPU as CPU: control
    participant Q as CommandQueue
    participant G as GPU

    B->>CPU: Frame(t)
    CPU->>CPU: input, collect completed async readbacks (previous frames)
    CPU->>Q: Execute() — deferred mutations
    CPU->>CPU: user game logic (systems) — control only
    CPU->>G: upload deltas (changed CPU-authoritative components)
    CPU->>G: record: physics step → transform propagation → culling → CBT update → draw → post → UI
    CPU->>G: Queue.Submit
    G-->>CPU: async readbacks (contacts, query results) arrive 1–2 frames later
```

#### Böngészőfüggő kerülőutak

Ideiglenes eltérések a szabványos használattól. Ha a böngésző viselkedése megváltozik, az utolsó oszlop
szerint kell visszaállítani őket.

| Kerülőút | Ok | Hol | Visszaállítás |
|---|---|---|---|
| **Windows alatt nem küldünk `powerPreference` beállítást** a `requestAdapter()` hívásban (máshol `HighPerformance`) | A Chrome Windowson figyelmen kívül hagyja, és minden indításkor figyelmeztet ([crbug.com/369219127](https://crbug.com/369219127)) | `engine/gpu/GpuContext.cpp`: `PowerPreferenceIgnored()` (JS-ben a platform alapján dönt) | Ha a Chrome Windowson is támogatja: a `PowerPreferenceIgnored()` feltétel és a hozzá tartozó `vt_gpu_is_windows` EM_JS törlése, a `powerPreference = HighPerformance` feltétel nélkül |
| A runtime-ot `GROWABLE_ARRAYBUFFERS` nélkül linkeljük (a tesztek Node alatt használják) | A Firefox WebGPU-ja elutasítja az átméretezhető ArrayBuffer nézeteit a `writeBuffer` & co. hívásokban | `runtime/CMakeLists.txt`, `editor/CMakeLists.txt` link opciók | Ha a Firefox elfogadja: a flag visszakapcsolható (kisebb JS-oldali overhead a memórianövekedésnél) |
| Minden mélységcsatolmány kap `depthClearValue`-t, `Load` esetén is | A böngésző JS-kötése `Load` mellett is ellenőrzi az értéket, és a C++ alapértelmezett NaN-t elutasítja | minden render pass (`engine/gpu`, `editor/app`) | Nem kell visszaállítani (ártalmatlan) |
| Bind group-gyorsítótárak a forrásobjektumot tartják meg, nem nyers handle-t hasonlítanak | Weben a felszabadított WebGPU-handle azonosítóját a következő objektum megkaphatja (ABA) | `ToneMapper`, `LightClusters` | Szabály, nem kerülőút: maradjon így |

### 5.2 Memóriakezelés és a végtelen futás szabályai

**Szabály:** minden lefoglalt erőforrásnak egyértelmű tulajdonosa van, és a tulajdonos szabadítja fel —
CPU-memória, GPU-erőforrás, JS-objektum és szerveroldali tárhely egyaránt. Nem számítunk arra, hogy egy
magasabb rendű rendszer (GC, oldal-újratöltés, operációs rendszer) majd elvégzi helyettünk.

| Erőforrás | Megoldás |
|---|---|
| Ideiglenes CPU-memória | képkocka-aréna (a ciklus végén törlődik), szint-aréna (jelenetváltáskor) |
| Motorobjektumok | pool allokátorok, generációs handle-ök, RAII |
| Felhasználói modul memóriája | **modularéna**: a modul minden foglalása ide kerül, és a kirakáskor egyben felszabadul ([11.4](#114-saját-modulbetöltő-szivárgásmentes-hot-reload)) |
| GPU-erőforrások | explicit `Destroy()` egy **késleltetett törlési soron**: a törlés akkor történik meg, amikor a `queue.OnSubmittedWorkDone` jelzi, hogy egy beküldött parancs sem használja már. A WebGPU-objektumokat nem bízzuk a GC-re. |
| JS-oldali objektumok | Monaco-modellek `dispose()`, eseménykezelők leiratkoztatása, `URL.revokeObjectURL`, workerek leállítása — mindegyik egy tulajdonos `Dispose()`-ában |
| Szerveroldali tárhely | blob szemétgyűjtés (hivatkozás nélküli blobok), lejárt feltöltési munkamenetek, fordítási cache méretkorláttal (LRU) |

**Egy fontos korlát:** a WebAssembly lineáris memóriája **nem tud zsugorodni**; amit egyszer lefoglalt,
azt csak újrahasznosíthatja. A cél ezért a **plató**: hosszú futás alatt a memóriahasználat egy állandó szint
körül maradjon. Eszközök hozzá:
- méretosztályos allokátorok (mimalloc, poolok) a töredezettség ellen;
- a *Profiler* panelen alrendszerenkénti foglalás, csúcsérték és töredezettségi mutató;
- debug buildben foglaláskövetés alrendszer-címkékkel és szivárgásjelentés modulkirakáskor és leálláskor;
  natív buildben AddressSanitizer és LeakSanitizer;
- **tartós (soak) tesztek** a CI-ban: órákig tartó ciklusok (jelenet be- és kitöltése, sokszáz hot reload,
  Play/Stop), ahol a memóriának platót kell mutatnia ([19. fejezet](#19-tesztelés)).

A szerkesztő memóriafigyelése és az újratöltési javaslat megmarad, de **csak utolsó biztonsági háló**,
nem a megoldás része.

#### 5.2.1 Töredezettség kezelése

Mivel a lineáris memória nem zsugorodik, a töredezettség közvetlenül növeli a csúcshasználatot, ezért
ugyanolyan szigorral kezeljük, mint a szivárgást.

| Terület | Megelőzés | Tömörítés (kompaktálás) |
|---|---|---|
| Rövid élettartamú foglalások | képkocka- és szint-arénák: egyben törlődnek, nem töredeznek | — |
| Kis, gyakori objektumok | méretosztályos poolok (azonos méretű slotok; a lyuk mindig újrahasznosítható) | — |
| ECS chunkok | rögzített 16 KB-os blokkok egy chunk-poolból | a félig üres chunkok összevonása a háttérben (az entitások áthelyezése; a handle-ök indirekciója miatt a hivatkozások nem sérülnek) |
| Nagy CPU-pufferek (assetek, dekódolás) | külön „nagyobjektum” régió, a kis foglalásoktól elválasztva; streaming fix méretű puffereken át | — |
| Felhasználói modul | saját aréna, a kirakáskor egyben felszabadul | — |
| **GPU-bufferek** (mesh-pool, objektum-, anyagbufferek) | saját suballokátor (TLSF-szerű), méretosztályokkal | **GPU-oldali kompaktálás**: `CopyBufferToBuffer` az új helyre, az eltolások frissítése az objektumbufferben, a régi terület késleltetett felszabadítása; képkockánként korlátozott mennyiségben, hogy ne okozzon akadást |
| GPU-textúrák | textúratömbök és -atlaszok azonos méretű rétegekkel | atlasz-újrapakolás jelenetváltáskor |

- A handle-alapú hivatkozás (nem nyers mutató) teszi lehetővé, hogy az objektumok mozgathatók legyenek.
- Mérőszámok a *Profiler* panelen: foglalt és ténylegesen használt bájtok, a legnagyobb szabad blokk,
  töredezettségi arány (CPU-heap, poolok, GPU-suballokátorok).
- A tartós tesztek a töredezettségi arányra is küszöböt ellenőriznek.

### 5.3 ECS és a GPU-n tárolt jelenet

Saját, archetípus-alapú ECS (SoA chunkok), stabil SDK-homlokzat mögött. A GPU-first elv miatt
**minden komponensnek van egy „mérvadó oldala”**:

| Komponenstípus | Mérvadó oldal | Szinkron |
|---|---|---|
| Vezérlési adat (játékállapot, bemenet, AI-döntések) | CPU | — |
| `LocalTransform`, anyag- és mesh-hivatkozás, fényparaméter | CPU, ha a logika írja | változás-alapú feltöltés a GPU-jelenetbe (delta) |
| Fizikai test pozíciója és sebessége, részecskék | **GPU** | a CPU csak kérésre kap másolatot, aszinkron, 1–2 képkocka késéssel |
| `WorldTransform`, láthatóság, LOD, tesszeláció | **GPU** | nem jut vissza a CPU-ra |

```mermaid
classDiagram
    class World {
        +CreateEntity() Entity
        +Add~T~(Entity, T)
        +Query~Ts~() QueryIterator
    }
    class Archetype
    class Chunk {
        <<16 KB, SoA>>
    }
    class GpuScene {
        +UploadDeltas(ChangeSet)
        +ObjectBuffer : storage
        +TransformBuffer : storage
    }
    class ChangeTracker {
        +MarkDirty(Entity, ComponentId)
        +Collect() ChangeSet
    }
    World "1" *-- "*" Archetype
    Archetype "1" *-- "*" Chunk
    World --> ChangeTracker
    ChangeTracker --> GpuScene
```

A felhasználói komponensek megkötései (fordítási időben, `static_assert`-tel ellenőrizve):
triviálisan másolható, standard elrendezésű, nincs virtuális függvény, nincs nyers mutató vagy birtokló mutató
(helyette handle). Így a motor memóriájában **soha nem marad mutató a felhasználói modul kódjára vagy adatára**,
ami a szivárgásmentes kirakás feltétele.

### 5.4 Job system

- Worker szálak (pthreads), munkalopásos sorok; feltétel a cross-origin isolation (COOP/COEP).
- A CPU-oldali munka itt már csak vezérlés: felhasználói rendszerek, asset-dekódolás, importálás, parancsrögzítés
  előkészítése. A WebGPU-parancsok beküldése a fő szálon történik.

### 5.5 Reflexió és szerializálás

Minden komponens reflexiós leírót kap (név, mezők, attribútumok, verziószám). Erre épül:
- a *Details* panel (automatikus inspector);
- a szerializálás: szerkesztéskor JSON (git-barát), exportkor tömör bináris formátum;
- a hot reload állapotmegőrzése;
- a verziómigráció ([16.3](#163-projektadat-migráció)).

### 5.6 Asset rendszer

```mermaid
stateDiagram-v2
    [*] --> Requested
    Requested --> Loading: async read (server blob or local file)
    Loading --> Decoding: worker thread
    Decoding --> Uploading: CommandQueue → GPU upload
    Uploading --> Ready
    Loading --> Failed
    Decoding --> Failed
    Ready --> Reloading: source changed
    Reloading --> Ready: swap at frame start
    Ready --> Releasing: refcount = 0
    Releasing --> [*]: deferred GPU destroy + CPU free
```

| Forrás | Futásidejű formátum | Megjegyzés |
|---|---|---|
| **OBJ + MTL** (alapértelmezett) | SolidMesh (zárt testekre) vagy indexelt háromszöghálózat; Blinn-Phong anyag | a thesis betöltőjének (tinyobjloader) utódja |
| glTF 2.0 | ugyanaz | másodlagos, később |
| PNG, JPG | KTX2 + Basis Universal, transzkódolás a támogatott GPU-formátumra | |
| Magasságtérkép | textúra + **conemap** (compute shaderrel generálva importáláskor, gyorsítótárazva) | cone step mappinghez |
| WGSL | preprocesszált forrás + permutációk | |

**MTL → Blinn-Phong megfeleltetés:**

| MTL | Anyagparaméter |
|---|---|
| `Ka` | ambient szín |
| `Kd`, `map_Kd` | diffúz szín és textúra |
| `Ks`, `map_Ks` | spekuláris szín és textúra |
| `Ns`, `map_Ns` | fényesség (Blinn-Phong kitevő) és textúra |
| `norm`, `map_Bump`, `bump` | normáltérkép |
| `disp` | magasságtérkép → domborzat (cone step mapping vagy linear search) |
| `d`, `Tr` | átlátszatlanság |
| `Ke`, `map_Ke` | emisszió |

### 5.7 Parancssor és visszavonás

A thesis `CommandQueue` és `ICommand` mintája megmarad, képkocka-aréna allokációval; a szerkesztőben
`IUndoableCommand` (`Undo`, `MergeWith`) adja az undo/redo vermet.

---

## 6. GPU-n futó rendszerek

### 6.1 Áttekintés

```mermaid
flowchart LR
    UP["Delta upload<br/>(CPU-authoritative)"] --> PHYS["Physics step<br/>(compute)"]
    PHYS --> TR["Transform propagation<br/>(compute, hierarchy levels)"]
    TR --> CULL["Culling<br/>frustum + Hi-Z occlusion"]
    CULL --> CBT["CBT tessellation update<br/>split / merge"]
    CBT --> DRAW["Indirect draws"]
    CULL --> LIGHT["Light clustering"]
    LIGHT --> DRAW
    PHYS --> RB["Async readback<br/>contacts, queries"]
```

### 6.2 Transzformációk és culling

- **Transzformáció-propagálás:** a hierarchia szintenként (mélység szerint) egy-egy compute dispatch-csel
  frissül; csak a megváltozott alfák számolódnak újra.
- **Culling:** frustum culling és két lépéses Hi-Z occlusion culling (az előző képkocka mélységpiramisa) compute-ban.
  A kimenet közvetlenül az indirect draw argumentumbuffer.

### 6.3 Adaptív tesszeláció: Concurrent Binary Tree (CBT)

A WebGPU-ban nincs hardveres tesszelációs shader, ezért a tesszeláció **compute-alapú**. Ehhez a kísérleti
**Concurrent Binary Tree** módszert használjuk:
- **CBT** (Dupuy, 2020): longest-edge bisection, a felosztás állapotát egy bitmező és annak összeg-redukciós
  fája tárolja, így sok GPU-szál párhuzamosan oszthat fel vagy vonhat össze háromszögeket.
- **Kiterjesztés tetszőleges hálózatra** (Benyoub és Dupuy, 2024): a bemeneti hálózat minden félélére egy
  felosztási primitív („bisector”) kerül, a CBT memóriapool-kezelőként működik. A szerzők konzolon 0,2 ms
  alatti költséget mérnek.
- Felhasználás: terep, görbült felületek (Geommod), távoli objektumok részletszint-kezelése.
- Szükséges WebGPU-képességek: storage buffer, atomikus műveletek, indirect dispatch és draw — mind elérhető.
- **Kapcsolat a SolidMesh-sel:** a CBT félél-szomszédságot igényel, a SolidMesh viszont nem tárol éleket
  explicit módon. A tesszelációhoz ezért a SolidMesh-ből **GPU-n származtatott, csak olvasható szomszédsági
  buffer** készül (a hálózat változásakor újraszámolva). A részleteket egy prototípus tisztázza
  ([21. fejezet](#21-nyitott-döntések-és-kutatási-kockázatok)).

### 6.4 Fizika

```mermaid
classDiagram
    class IPhysicsWorld {
        <<interface>>
        +CreateBody(BodyDesc) BodyHandle
        +DestroyBody(BodyHandle)
        +Step(dt)
        +RaycastAsync(Ray) Future~RayHit~
        +PollContactEvents() span~ContactEvent~
    }
    class JoltPhysicsWorld {
        <<CPU worker threads>>
    }
    class IGpuSimulation {
        <<interface>>
        +Record(ComputePassEncoder)
        +SetColliders(span~ColliderProxy~)
    }
    class GpuParticles
    class GpuCloth
    IPhysicsWorld <|.. JoltPhysicsWorld
    IGpuSimulation <|.. GpuParticles
    IGpuSimulation <|.. GpuCloth
    JoltPhysicsWorld ..> IGpuSimulation : collider proxies
```

- **Homlokzat:** a publikus `IPhysicsWorld` interfész stabil, az implementáció cserélhető.
- **Merevtest-szimuláció: Jolt Physics** (CPU, többszálú) — ez a backend marad. Tudatos kivétel a GPU-first
  elv alól, mert kevés, elágazó logikájú test esetén a CPU hatékonyabb.
- **GPU-alapú kiegészítő modulok** saját interfészek mögött (`IGpuSimulation`): részecskék, ruha, puha testek,
  folyadék, tömeges egyszerű testek (XPBD, *Augmented Vertex Block Descent*; széles fázis LBVH-val vagy térbeli
  hash-sel). A Jolttal kétirányú csatolás (a GPU-modulok a Jolt testeit ütköztethető alakzatként látják).
- Az `IPhysicsWorld` homlokzat továbbra is cserélhető (SOLID); egy esetleges saját implementáció ugyanazokon a
  szerződésteszteken fut.
- **Munkamegosztás a CPU és a GPU között:** a GPU akkor nyer, ha sok, hasonló elem dolgozik párhuzamosan
  (sok ezer test, részecskék, ruha, folyadék). Kevés, sok elágazással kezelt test esetén a dispatch- és
  visszaolvasási többletköltség miatt a CPU is versenyképes. Ezért a merevtestek a Jolton maradnak, a tömeges
  szimulációk a GPU-modulokra kerülnek.
- **Az API aszinkron** (`RaycastAsync`, kontaktesemények a következő képkockában), így egy későbbi
  implementációcsere nem töri el a felhasználói kódot.

### 6.5 Egyéb GPU-rendszerek

Részecskék, csontváz-animáció (skinning), fényklaszterezés, mélységpiramis, conemap-generálás — mind compute shaderben.

---

## 7. Renderer

### 7.1 Rétegek

```mermaid
flowchart TB
    subgraph render["render/"]
        RG["Render graph"]
        SM["Shading models<br/>(strategy)"]
        LS["Lights & shadows"]
        REL["Relief mapping<br/>cone step / linear search"]
        P2D["2D path"]
        POST["Post-processing"]
        DBG["Debug views"]
    end
    subgraph gpu["gpu/"]
        PC["Pipeline cache"]
        BG["Bind group cache"]
        UP["Upload ring buffer"]
        DD["Deferred destruction"]
        POOL["Resource pools"]
    end
    render --> gpu --> WGPU["webgpu_cpp.h"]
```

A `gpu/` réteg vékony, WebGPU-specifikus; egy jövőbeli WebGL2 fallback ennek második implementációja lenne.

### 7.2 Bind group konvenció

| Group | Tartalom |
|---|---|
| `@group(0)` | képkocka: kamera, idő, fények, klaszterek, árnyékatlasz |
| `@group(1)` | pass: előző pass kimenetei |
| `@group(2)` | anyag: textúrák, sampler, anyagparaméter-buffer |
| `@group(3)` | rajzolás: objektum- és transzformáció-bufferek |

### 7.3 GPU-vezérelt rajzolás

Közös vertex- és index-pool, objektumadatok storage bufferben, compute culling → batch-enként egy
`DrawIndexedIndirect` (vagy `multiDrawIndirect`, ha a böngésző kísérleti feature-ként kínálja).

### 7.4 Árnyalási modellek (Strategy)

```mermaid
classDiagram
    class IShadingModel {
        <<interface>>
        +Id() ShadingModelId
        +ShaderPath() string
        +MaterialLayout() ParamLayout
        +FromMtl(MtlMaterial) MaterialParams
    }
    class BlinnPhongModel
    class GgxMicrofacetModel {
        <<later>>
    }
    class PbrMetalRoughModel {
        <<later>>
    }
    IShadingModel <|.. BlinnPhongModel
    IShadingModel <|.. GgxMicrofacetModel
    IShadingModel <|.. PbrMetalRoughModel
```

- **1. modell: egyszerűsített Blinn-Phong:**
  `L = ka·ambient + Σ light·(kd·max(N·L, 0) + ks·max(N·H, 0)^Ns)`
- A shaderoldali szerződés egységes: minden modell ugyanazt a függvényt valósítja meg
  (`fn shade(surface: Surface, light: LightSample, view: vec3f) -> vec3f`), a modellt a
  `SHADING_MODEL` permutáció választja ki.
- A `Surface` struktúra és az anyag-adatformátum **verziózott és bővíthető**: a későbbi microfacet vagy PBR
  modellek új mezőket (roughness, metallic, F0) adnak hozzá, a Blinn-Phong anyagok pedig migrációval
  konvertálhatók.

### 7.5 Fények és árnyékok

| Fénytípus | Árnyék |
|---|---|
| Irányfény | cascaded shadow map (2–4 kaszkád) |
| **Spotfény** | **egyetlen 2D árnyéktérkép** (perspektív vetítés a kúp szögével) — ennyi elég |
| Pontfény | 6 irány (kocka), vagy később dual-paraboloid |

Mindegyik térkép egy közös **árnyékatlasz** csempéje. Az atlasz nem a spotfények miatt kell, hanem azért,
hogy minden árnyék egyetlen textúra-bindingon legyen elérhető (kevesebb bind group-váltás, kevesebb
erőforrás-limit), és hogy a fények fontosság szerint kaphassanak eltérő felbontást.

### 7.6 Domborzat: cone step mapping (a thesis témája)

- Anyagszintű funkció: `relief = none | linear_search | cone_step`.
- A conemap importáláskor compute shaderrel készül a magasságtérképből (a thesis `ConemapGenerator`-ának
  utódja), és asset-ként gyorsítótárazódik.
- A fragment shader ray marchingja a thesis WGSL-re portolt moduljaiból áll
  (`engine/shaders/relief/cone_step.wgsl`, `linear_search.wgsl`).
- A CSM és a tesszeláció dinamikus váltása egyelőre nem része a tervnek (fejlesztési lehetőség, [22. fejezet](#22-fejlesztési-lehetőségek)).
- A thesis debug-nézetei (sugárútvonalak, lépésszám, kúpok, belépési és kilépési mélység) a szerkesztő
  *Viewport* debug-módjai lesznek. Elkészült: `RenderDebugMode` (lépésszám-hőtérkép, magasság,
  kúpnyílás, fényszám klaszterenként) a `FrameUniforms::debug` mezőn át.
- Magasságtérkép-asset: az MTL `disp` képe (stb_image, 16 bites PNG is) a `ModelUploader`-ben a kúptérkép
  rétegméretére mintavételeződik, és saját kúptérkép-réteget kap (`disp -bm <mélység> -s <u> <v> <w>`).

### 7.7 2D útvonal, utófeldolgozás, debug

- 2D: instanced sprite-ok, atlaszok, tilemap chunkok, rétegek.
- Utófeldolgozás: HDR → tonemapping, bloom, FXAA/TAA.
- Debug: SSBO-s debug (aszinkron visszaolvasás), debug-vonalak, GPU időmérés pass-onként.

---

## 8. Geometria: SolidMesh, görbék, felületek

### 8.1 SolidMesh

A szerkesztőbeli objektum-szerkesztés (modellezés) a **SolidMesh** reprezentációra épül a half-edge helyett.

| Tulajdonság | SolidMesh (a forrás szerint) |
|---|---|
| Hatókör | háromszöghálózatok, **zárt testek** felülete |
| Élek | nincsenek explicit módon tárolva |
| Tárigény | kb. 24 szám csúcsonként (half-edge: kb. 30) |
| Sebesség | Loop-felosztásban kb. 10× gyorsabb a half-edge-nél (a szerzők Unity/C# mérése, kis modelleken) |

Tervezési következmények:
- **Nem zárt hálózatok** (síklapok, nyitott OBJ modellek) a SolidMesh hatókörén kívül esnek. Ezekre egy egyszerű
  indexelt háromszöghálózat a tartalék reprezentáció, amely renderelhető, de korlátozottan szerkeszthető.
  Importáláskor a motor ellenőrzi a zártságot, és jelzi az eredményt.
- A szerkesztőműveletek (felosztás, extrudálás, simítás) a GPU-first elv szerint **compute shaderben** futnak
  a SolidMesh GPU-n tárolt példányán; a CPU csak a műveletet indítja (parancsként, visszavonhatóan).
- A CBT tesszelációhoz szükséges szomszédsági adatot a SolidMesh-ből származtatjuk ([6.3](#63-adaptív-tesszeláció-concurrent-binary-tree-cbt)).
- A módszer új, és a publikált mérések kis modelleken készültek; a nagy hálózatokon mutatott viselkedését
  prototípus méri ki ([21. fejezet](#21-nyitott-döntések-és-kutatási-kockázatok)).

### 8.2 Görbék és felületek (a Geommod alapján)

- Bézier- és B-spline görbék, Bézier-felületek, interpoláló görbék és felületek; kiértékelés WGSL-ben
  (a Geommod GLSL moduljainak portja: `engine/shaders/geometry/`).
- Felhasználás: utak, pályák, kamera-útvonalak, procedurális geometria; a felületek a CBT-vel adaptívan
  tesszelálódnak.
- Részletes terv: [CurvesAndSurfaces.md](CurvesAndSurfaces.md) (asset-formátum, GPU-folyamat, szerkesztő,
  fázisok G1–G5).

---

## 9. Shader rendszer

```mermaid
flowchart LR
    SRC["Project shaders<br/>shaders/**/*.wgsl"] --> PRE["Preprocessor<br/>#include #define #undef<br/>#if #ifdef #ifndef #elif #else #endif<br/>#pragma once / permutation"]
    LIB["Engine library<br/>engine/shaders/**/*.wgsl"] --> PRE
    PRE --> MAP["Source map"]
    PRE --> PERM["Permutations + WGSL override constants"]
    PERM --> CSM["CreateShaderModule"]
    CSM --> INFO["GetCompilationInfo"] --> MAP --> ERR["Errors in editor / IDE"]
    CSM --> PIPE["Pipeline cache (async)"]
```

**Direktívák:** `#include`, `#define`, `#undef`, `#if`, `#ifdef`, **`#ifndef`**, `#elif`, `#else`, `#endif`,
`#pragma once`, `#pragma permutation NAME v1 v2 …`. Include-őrök `#ifndef`-fel vagy `#pragma once`-szal.

**Mappák és include-feloldás:** a motor és a felhasználó shaderei is tetszőleges almappákba rendezhetők.

| Forma | Feloldás |
|---|---|
| `#include <engine/shading/blinn_phong.wgsl>` | a motor shader-könyvtára (`engine/shaders/`); csak olvasható, a projekt motorverziójához kötött |
| `#include "materials/rock.wgsl"` | a projekt `shaders/` mappájához képest |
| `#include "./noise.wgsl"`, `"../common/util.wgsl"` | az aktuális fájlhoz képest; a `shaders/` mappából nem lehet kilépni |

```
MyGame/shaders/
├── materials/
│   ├── rock.wgsl
│   └── water/
│       └── water.wgsl
├── post/
│   └── vignette.wgsl
└── common/
    └── noise.wgsl
```

A felületi shader szerződése, a forrástérkép és a hot reload változatlan az 1. tervezethez képest.

---

## 10. Játék UI rendszer

Teljesen canvasba renderelt, retained-mode widget-fa: flexbox-szerű elrendezés (Yoga), MSDF szöveg,
batch-elt rajzolás saját passban, egér/érintés/gamepad navigáció, C++ API, később deklaratív leírófájl.

---

## 11. Felhasználói C++ játékkód

### 11.1 SDK homlokzat

Egyetlen header (`sdk/include/verteron/sdk.h`, a modul ABI-ja a `verteron/abi.h`-ban). A valós API
(M5) — a lekérdezés a `SystemContext`-en át megy, nem a rendszer paraméterlistáján:

```cpp
#include <verteron/sdk.h>

// Rotates entities around the Y axis.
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

- Fázisok: `Start` (Play indításakor egyszer), `Update`, `LateUpdate`. A `const T` a lekérdezésben csak
  olvasást jelent.
- **Párhuzamos lekérdezés (ABI 3):** `ctx.ParallelEach<A, const B>(fn)` / `ParallelEachWithEntity` — a
  lekérdezés chunkjait a motor job systemének workerei dolgozzák fel egyszerre (`queryParallel`). A
  függvény csak a kapott komponenseket módosíthatja, és csak naplózhat (`vt::Log`) meg billentyűt kérdezhet;
  bármely más host-hívás (létrehozás, törlés, Add/Remove, Get/Read, egymásba ágyazott lekérdezés) vagy egy
  trap a hívó rendszert hibával leállítja. A modul heapje szálbiztos, így a függvény foglalhat is.
- A `SystemContext` entitást hoz létre/töröl, komponenst ad/vesz el (a szerkezeti műveletek a rendszer
  után, késleltetve hajtódnak végre), billentyűt kérdez le (`KeyDown`), naplóz (`vt::Log`).
- A mezők leírása (`VT_FIELD` + `Range`/`Hidden`/`ReadOnly`/`Color`/`EnumNames`) a szerkesztő Details
  paneljét és a jelenetfájl mentését is adja; a motor futásidejű komponenstípusként regisztrálja
  (`ComponentRegistry::RegisterRuntime`).
- A játékkód **szabadon álló C++20 + a szabványkönyvtár csak headerből álló része** (`<vector>`,
  `<array>`, `<algorithm>`, `<functional>`, `<optional>`, `<span>`, `<cmath>` …). Ami a libc++ lefordított
  könyvtárában él (`std::string`, `std::to_string`, `std::unordered_map`, iostream, beépített típusok
  `std::sort`-ja alapértelmezett összehasonlítással), az nem érhető el: oldalmodulban a gyenge
  szimbólumok mindig importként oldódnak fel, a libc++ ezért nem linkelhető bele. A fordító ezt a
  függvény C++ nevével és tanáccsal jelzi (pl. `vt::String<N>`, lambda-összehasonlító).
- Engedélyezett importok: egyetlen forrás, `sdk/module-imports.txt`; ebből generálódik a betöltő listája,
  és ezt olvassa a fordítószolgáltatás importellenőrzése is.

### 11.2 Fordítási módok

| | Szerkesztő | Export |
|---|---|---|
| Kimenet | áthelyezhető (relocatable) WASM modul (`build/game.wasm` a projektben) | ugyanaz a modul a `game.pak`-ban |
| Betöltés | **saját modulbetöltő** (11.4) | a lejátszó (`runtime`) ugyanazzal a betöltővel |
| Fordítás | szerver (`compiler` szolgáltatás) vagy helyben (SDK) | nincs külön fordítás: az export a meglévő modult csomagolja |

**Döntés (M6):** az export nem linkeli statikusan (LTO-val) a játékot a motorral, hanem a közös, előre
fordított lejátszó tölti be ugyanazt az oldalmodult, mint a szerkesztő. Így az exporthoz nem kell a motor
könyvtára a fordító-image-ben, az export azonnali (a böngészőben készül), és a szerkesztőben tesztelt
kódút fut. Ára a host-hívások táblán át történő hívása és a motor+játék közötti LTO hiánya; a statikus
link később optimalizációként (`vt export --static`) hozzáadható ugyanarra a csomagformátumra.

**Helyi fordítás (SDK, `sdk-v*` kiadás).** A `verteron-sdk-<verzió>` csomag: `bin/vt` (a fordítószolgáltatás
saját TypeScript-kódja egy szkriptbe csomagolva, így ugyanazok a kapcsolók, forrásszabályok, importellenőrzés
és hibaüzenetek), `include/verteron/`, CMake-csomag (`find_package(VerteronSDK)` +
`verteron_add_game_module()`), sablonok, `module-flags.json`, `module-imports.txt`, `emsdk-version`.

- `vt new <mappa>` projektet hoz létre (`src/game.cpp`, `scenes/main.vtscene` kamerával, fénnyel és a
  kezdőkód által mozgatott kockával, `CMakeLists.txt`, `.gitignore`); `vt build` a `src/**`-t a
  `build/game.wasm`-ba fordítja (objektum-gyorsítótár a `build/cache/`-ben); `vt export` a játszható
  mappát írja a `build/export/`-ba (ugyanaz, mint a szerkesztő *Export game*-je; a lejátszó az SDK
  `player/` mappájában van); `vt check` egy modul importjait ellenőrzi; `vt version` az SDK-, ABI- és
  Emscripten-verziót mutatja.
- A fordítókapcsolók egyetlen forrása az `sdk/module-flags.json`: ezt olvassa a fordítószolgáltatás, a
  `vt`, a CMake-csomag és a motor tesztfixture-jei. A szolgáltatás image-ében az Emscripten-gyorsítótárat
  is a `vt build` tölti fel (utána fagyasztott).
- A CMake-út az IDE-knek ad `compile_commands.json`-t, és ugyanazokkal a kapcsolókkal fordít, az importokat
  is ellenőrzi, de a szerver forrásszabályait nem (azokat csak a `vt build` alkalmazza).
- A szerkesztő a helyi munkamappán át veszi át a `build/game.wasm`-ot (hot reload); compiler szolgáltatás
  nélküli szerveren ez a játékkód útja.
- Az ABI csak bővül (a host-függvénytábla végére kerülnek az újak): régebbi SDK-val fordított modul
  újabb motorban is fut, az újabb SDK-val fordított modul a régebbi motorban nem regisztrál.
- Linuxon és macOS-en; Windowson WSL-lel vagy a CMake-úton (`emcmake`).

### 11.3 Fordítási folyamat

```mermaid
sequenceDiagram
    autonumber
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
    A-->>B: {state: succeeded | failed, diagnostics}
    B->>A: GET /api/builds/:id/module
    B->>B: write /project/build/game.wasm
    B-->>E: build event, then files_changed [build/game.wasm]
    E->>E: GameCodeController: stop Play, hot reload with state transfer (11.5)
```

- **App szolgáltatás** (`BuildService`): a buildek memóriában élnek (egy app konténer; újraindításkor a
  szerkesztő újrakéri). Projektenként legfeljebb egy várakozó build: egy újabb kérés a várakozó forrásait
  cseréli, így egymás utáni mentések egyetlen fordítást indítanak. Az eredmény 10 percig tölthető le.
- **Fordítószolgáltatás** (`verteron-compiler` image, opcionális szolgáltatás): csak a belső `builder`
  hálózaton van (nincs adatbázis, nincs internet), közös tokennel (`COMPILER_SECRET`). Egyszerre egy
  feladat; csak olvasható gyökér-fájlrendszer, `/tmp` tmpfs, memória- és folyamatkorlát.
  Az image a hivatalos Emscripten image-ből csak a side modul fordításához használt fájlokat veszi át
  (clang, wasm-ld, wasm-opt, llvm-objcopy, llvm-cxxfilt, a Clang headerei, a Python-meghajtó és a
  kezdőjáték fordításával feltöltött gyorsítótár), és a slim Node.js image-en futtatja Python 3-mal, egy
  rétegbe lapítva; az utolsó build-lépés fagyasztott gyorsítótárral fordít, így a hiányzó fájl a buildet
  töri el.
- **Forrásszabályzat** (`server/src/compiler/sourcePolicy.ts`): fájlnevek (`src/**/*.cpp|h…`), méretek,
  majd tokenszintű vizsgálat (kommentek és sztringliterálok nélkül, sorfolytatások összevonva): tiltott a
  makróval számolt vagy abszolút/`..` include, a platform-headerek (Emscripten, WASI, POSIX I/O,
  szálak), `#embed`, `#include_next`, `#line`, `#pragma` (csak `once`), `_Pragma`, `__has_include`,
  inline assembly, `EM_JS`/`EM_ASM`, egyedi import/export nevek, `thread_local`, a függvénytábla
  builtinjei és a tokenösszefűzés (`##`, mert abból bármelyik tiltott azonosító összerakható).
- **Fordítás:** rögzített kapcsolók, `-nostdinc -nostdinc++`, a rendszer-include könyvtárakat az em++
  saját keresési listájából adjuk vissza; a gyermekfolyamatok minimális környezetet kapnak; fájlonkénti
  időkorlát; tartalom szerinti objektum-gyorsítótár (`compile_cache` kötet, LRU, 512 MB).
- Szerver nélkül (nincs `COMPILER_URL`): a build állapota `unavailable`, a modul az SDK-val (`vt build`,
  11.2) helyben fordítható, és a helyi munkamappán át `build/game.wasm`-ként kerül a projektbe.

### 11.4 Saját modulbetöltő (szivárgásmentes hot reload)

Az Emscripten `dlclose` nem szabadítja fel a modul memóriáját. Ezért **saját betöltőt** írunk, amely a
modul teljes életciklusát a mi kezünkben tartja:

```mermaid
sequenceDiagram
    autonumber
    participant L as ModuleLoader
    participant A as ModuleArena
    participant T as TableAllocator
    participant W as Workers
    participant M as User module

    Note over L: Load
    L->>L: parse dylink.0 (memory size/align, table size)
    L->>A: allocate data segment + module heap
    L->>T: reserve function-table slot range
    L->>W: instantiate on every thread (same bases)
    L->>M: instantiate(imports: engine API, memory, table, __memory_base, __table_base, malloc/free bound to arena)
    L->>M: __wasm_apply_data_relocs, __wasm_call_ctors
    L->>M: vt_module_register(registry)

    Note over L: Unload (hot reload or project close)
    L->>M: vt_module_shutdown, static destructors (SDK atexit registry)
    L->>L: unregister systems/components, verify no references remain
    L->>T: null out + release table slots (all threads)
    L->>A: release the whole arena (data + heap) in one step
    L->>W: drop Instance/Module references on every thread
```

- A modul `malloc`/`free`/`operator new` importjai a modul **saját arénájához** vannak kötve, így minden
  foglalása egy helyen van, és a kirakáskor egyben felszabadul.
- A motor memóriájában nem maradhat hivatkozás a modulra: a komponensmegkötések ([5.3](#53-ecs-és-a-gpu-n-tárolt-jelenet))
  és a rendszerregisztráció ellenőrzése ezt garantálja. Debug buildben a kirakás után ellenőrizzük, hogy a
  táblában és a regisztrációkban nincs megmaradt hivatkozás.
- A függvénytábla szálanként külön létezik (WebAssembly-sajátosság), ezért a betöltés és a kirakás minden
  workeren ugyanazokkal a slotokkal, a job system tétlen pontján (képkocka-határon) történik.
- `thread_local` nem engedélyezett a felhasználói kódban (a forrásellenőrzés szűri): a modul TLS nélkül,
  osztott memóriával épül.
- A lefordított gépi kódot a böngészőmotor szabadítja fel, amikor már semmi nem hivatkozik a modulpéldányra;
  a mi felelősségünk, hogy minden hivatkozást elengedjünk (ezt a debug-ellenőrzés igazolja).
- **Kockázat:** közepes-magas mérnöki munka; korai prototípus szükséges ([21. fejezet](#21-nyitott-döntések-és-kutatási-kockázatok)).

#### 11.4.1 A prototípus eredményei (M1)

A prototípus (`engine/module/`) működik; a tesztek WebAssembly alatt futnak (`tests/module/`).

- **Fordítás:** `em++ -O2 -fno-exceptions -fno-rtti -matomics -mbulk-memory -sSIDE_MODULE=2
  -sEXPORTED_FUNCTIONS=_vt_module_register,... -Wl,--shared-memory`. A `-pthread` kapcsoló **nem** kell:
  az a TLS-inicializálás miatt `pthread_self` és `emscripten_builtin_memalign` importot hozna. A
  `-matomics -mbulk-memory --shared-memory` hármas osztott memóriát importál TLS nélkül.
- **Importok:** `env.memory` (osztott), `env.__indirect_function_table`, `__memory_base`, `__table_base`,
  `__stack_pointer`, valamint egy rögzített C/C++ futásidejű függvénylista (`malloc`/`free`/`new`/`delete`
  változatai, `__cxa_atexit`, `memcpy` stb.). Minden más import — a GOT-importokat is beleértve — tiltott,
  és a betöltés előtt ellenőrizzük (allowlist, ld. a fordítóbiztonsági modellt).
- **Saját verem:** a modul saját árnyékvermet kap (64 KB) a modulheapből; a `__stack_pointer` egy új,
  módosítható globális. Így a motor veremmutatóját nem kell exportálni.
- **Memória:** a statikus adat, a verem és a modul minden foglalása egy `ModuleHeap`-ben van
  (méretosztályos lapok + nagy blokkok, 64 KB-ra igazítva). A kirakás egyben felszabadít mindent, a modul
  által elszivárogtatott memóriát is (a teszt ezt ellenőrzi).
- **Függvénytábla:** a slottartományokat egy folyamatszintű `TableAllocator` osztja ki és hasznosítja újra;
  200 újratöltés után a tábla mérete és a memóriahasználat is változatlan (plató).
- **Hibatűrés:** a modul exportjait JS-burkoló hívja `try/catch`-csel, így egy trap (pl. `unreachable`)
  hibaként érkezik vissza, és nem viszi le a motort.
- **Motor-API:** a `VtModuleHost` függvénymutatóin át, közvetlen `call_indirect`-tel (JS nélkül).
- **M5-ben elkészült:** a komponens- és rendszerregisztráció kezelése kirakáskor (11.5), a libc++
  importkérdése (11.1), a szálankénti példányosítás és az aszinkron fordítás (11.4.2).

#### 11.4.2 Szálankénti példányosítás és aszinkron fordítás (M5)

- A `ModuleLoader` opcionálisan egy `JobSystem`-et kap. Betöltéskor a modult előbb a fő szálon
  példányosítja (adatrelokáció, statikus konstruktorok), majd a `JobSystem::RunOnEachWorker`-rel minden
  workeren is: ugyanazzal a `__memory_base`-szel és `__table_base`-szel, saját árnyékveremmel (a
  modulheapből). A worker táblája szükség esetén előbb nő; a példányosítás tölti fel a slotjait. Az
  osztott memóriás modul az adatszegmenseit csak egyszer inicializálja, ezért a workereken nem fut újra
  sem az adat, sem a konstruktor (a teszt relokált mutatóval és konstruktorral ellenőrzi).
- Kirakáskor minden szál eldobja a példányát és nullázza a tábla-slotjait; a tartomány utána
  újrahasznosul (20 újratöltés workerekkel: a tábla mérete változatlan).
- Betöltés és kirakás csak akkor történik, amikor nem fut modulkód jobban (a szerkesztőben képkocka-
  határon); a `RunOnEachWorker` a fő szálon pörögve vár (a böngésző fő szála nem blokkolhat).
- Egy trap a modul veremmutatóját nem állítja vissza: hiba után a `ResetStacks` minden szálon visszaállítja
  (a motor saját veremmutatóját a JS-hívóburok menti és állítja vissza, mert a trap motorkeretet is
  lebonthat, pl. egy tiltott host-hívásnál).
- **Aszinkron fordítás:** `BeginLoad` ellenőriz és `WebAssembly.compile`-lal a háttérben fordít; a `Poll`
  a kész modult példányosítja. A `GameCode` ezt kétlépcsősen adja tovább (`BeginLoad` → `PollLoad` →
  `FinishLoad`), így a szerkesztő a cserét maga időzíti (előbb leállítja a Play-t). Fordítás közben
  érkező újabb build lecseréli a folyamatban lévőt; a megszakított fordítás eredménye elvész.
- A szerkesztő `GameCodeController`-e legfeljebb 4 workeres job systemet indít a játékkódnak, és minden
  képkockán (rajzolás nélkül is) lekérdezi a betöltést.

### 11.5 Hot reload

Szimuláció szüneteltetése → a felhasználói komponensek szerializálása (reflexió) → kirakás (11.4) →
betöltés → visszatöltés mezőnév alapján, migrációval → folytatás. Hiba esetén a régi modul marad.

Megvalósítás (M5, `engine/script/GameCode`, `editor/core/GameCodeController`):

- Az új modult előbb példányosítjuk; a régi komponensek állapotát nyers bájtként és a típusleírás
  másolataként mentjük; a régi regisztrációkat töröljük, a régi modult kirakjuk, az újat regisztráljuk,
  majd az állapotot mezőnév szerint visszatöltjük (azonos típus és méret; sztringek a rövidebb méretig).
  Az új mezők az alapértéküket kapják. Ha az új modul regisztrációja hibás, a régi bájtokat töltjük be
  újra, és visszaállítjuk az állapotukat.
- Play módban a szerkesztő előbb leállítja a Play-t (a Play-pillanatkép a régi komponensazonosítókat
  tartalmazza), az újratöltés után pedig törli a visszavonási előzményeket (ugyanezért).
- A rendszerek hívása trap-biztos trambulinon át megy; egy trap leállítja a játékkódot, és a hibát a
  napló meg az állapotsor mutatja.
- A betöltetlen játékkód komponensei a jelenetfájlban megmaradnak (`PendingComponent`): változatlanul
  visszamentjük őket, és a típus regisztrálásakor hozzáadjuk az entitásokhoz. A szerkesztő a projekt
  megnyitásakor a modul betöltését a jelenet előtt indítja el.
- A szerkesztő a modult a háttérben fordítja (11.4.2); a projekt megnyitásakor a jelenet ezért gyakran a
  modul előtt töltődik be, és a játékkód komponensei `PendingComponent`-ként várnak, amíg a modul kész.

---

## 12. Szerkesztő

### 12.1 Bővíthető panelrendszer

```cpp
// A dockable editor panel. New panels are added by implementing this interface
// and registering the type; no existing code needs to change.
class IEditorPanel {
public:
    virtual ~IEditorPanel() = default;
    virtual PanelInfo Info() const = 0;               // id, title, menu path, default dock slot
    virtual void OnGui(EditorContext& ctx) = 0;       // draw the panel
    virtual RedrawPolicy Redraw() const { return RedrawPolicy::OnInput; }
    virtual void OnEvent(EditorContext& ctx, const EditorEvent&) {} // scene replaced, focus, rename...
};

// Explicit registration at start-up (editor/panels/BuiltinPanels.cpp). Self-registration through static
// initializers is unreliable in static libraries: the linker drops objects nobody references.
registry.Register<ContentBrowserPanel>();
```

- Szerkesztési modell (M3): minden jelenetmódosítás `IUndoableCommand` az `UndoStack`-en (256 lépés);
  a folyamatos húzások (gizmo, csúszkák) egy lépéssé olvadnak. Létrehozás/törlés `EntitySnapshot`-tal
  ugyanazokat az entitásokat (index + generáció) állítja vissza, így a hivatkozások épek maradnak.
- **Play mód**: belépéskor a teljes világ pillanatképe készül, a rendszerek (egyelőre a beépítettek, pl.
  `Spin`) futnak, a módosítások nem kerülnek az undo-verembe; Stop pontosan visszaállítja a jelenetet.
- Kijelölés a viewportban GPU-picking: külön rg32uint passz írja az entitás (index, generáció) párját a
  kamera látható példányaiból; ugyanebből a pufferből rajzolódik a kijelölés körvonala. A rács és a
  körvonal overlay-passz a tone mapping után, a jelenet mélységpufferével tesztelve.

- Az `EditorContext` homlokzat adja a szolgáltatásokat (kijelölés, parancssor, asset-adatbázis, eseménybusz,
  beállítások); a panelek nem ismerik egymást, csak eseményeken keresztül kommunikálnak.
- Alappanelek: Viewport, Outliner, Details, Content Browser, Output, Profiler, Project Settings,
  **Upload Manager**, Shader Errors, Mesh Tools (SolidMesh-szerkesztés), **Compute Passes** (a képkocka
  GPU-passzai), **WGSL Preview** (a kiválasztott shaderpermutáció preprocesszált forrása).
- Kinézet és alapértelmezett dokkelrendezés: [design/VisualDesign.md](design/VisualDesign.md) (tokenek,
  ImGui-színmegfeleltetés, a referencia-mockupok).
- Később a felhasználó is írhat saját szerkesztőpanelt a játékmoduljából (fejlesztési lehetőség).

### 12.2 Munkamappa (File System Access API)

- A mappaválasztó **nem nyílik meg automatikusan**. A projekt megnyitásakor üzenet jelenik meg
  („Choose a local workspace folder to edit code in your own IDE”) egy **Choose folder…** gombbal; a gomb
  nyitja meg a `showDirectoryPicker`-t. A böngésző egyébként is csak felhasználói műveletre engedi megnyitni.
- Ha a felhasználó nem választ mappát, a szerkesztő Monacóval és szerveroldali tárolással teljes értékűen működik.
- Változásfigyelés: `FileSystemObserver` az elsődleges, polling a tartalék.
- A munkamappa szerkezete, az ütközéskezelés és a saját írások felismerése az 1. tervezet szerint, a 12.4 fejezet
  mentési modelljéhez igazítva.
- Megvalósítás (M4): a mappa-handle IndexedDB-ben marad, újratöltés után **Reconnect** kér engedélyt.
  Első csatlakozáskor ütközés esetén választani kell (a projekt vagy a mappa tartalma nyerjen); utána
  kétirányú tükrözés: a saját írásokat a tartalom-hash ismeri fel, így nem keletkezik visszhang.

### 12.3 Monaco

- **Mindig elérhető**, akkor is, ha a File System Access API támogatott (pl. gyors javításhoz).
- **Lusta, igény szerinti betöltés:** az első megnyitáskor töltődik le.
- **Minimalista:** szerkesztőmag és C++, illetve WGSL szintaxisszínezés; semmi más (nincs kódkiegészítés,
  nyelvi worker, minitérkép).
- Ha a fájlhoz munkamappa is tartozik, a Monaco a munkamappába ír, így a natív IDE is látja a változást.
- Megvalósítás (M4): `monaco-editor` 0.58 ESM-ből esbuilddal csak az `editor.api` + C++ és WGSL színezés
  (≈ 3 MB, `/static/js/monaco/`), egy szerkesztő-workerrel; a szerkesztőben a fájl dupla kattintással
  nyílik (Content Browser → Files), Ctrl+S ment, Esc bezár.

### 12.4 Mentések és autosave

```mermaid
flowchart LR
    CH["Change in editor<br/>or workspace"] --> DIRTY["Working copy dirty"]
    DIRTY -->|"every N min (default 2)<br/>+ on tab hide"| AS["Autosave (async)<br/>overwrites the single<br/>autosave slot"]
    DIRTY -->|"Ctrl+S / Save"| MS["Manual save<br/>max 5 per project"]
    MS -->|"limit reached"| DLG["Dialog: overwrite oldest /<br/>choose one to delete / export project"]
    AS --> SRV[("Server")]
    MS --> SRV
```

- **Autosave:** projektenként egyetlen, felülírt hely. Rendszeres időközönként (alapértelmezés: 2 perc,
  beállítható) és a böngészőlap elrejtésekor, csak ha van változás. Aszinkron: a pillanatkép egy workerben
  készül, és csak a hiányzó blobok töltődnek fel; a szerkesztés közben folytatódik.
- **Manuális mentés:** legfeljebb 5 projektenként (szerveroldalon beállítható). A korlát elérésekor
  párbeszédablak jelenik meg: a legrégebbi felülírása, egy kiválasztott törlése, vagy a projekt exportálása.
- **Rendszermentés:** egy hely, amely főverzió-frissítés előtt automatikusan készül (felülírva).
- **Projektexport:** a teljes projekt (kód, shaderek, jelenetek, assetek, beállítások) ZIP-ben, a kliensen
  előállítva (streaming, workerben). Ugyanígy importálható is.

### 12.5 Feltöltő modul

```mermaid
flowchart LR
    IN["Drop on canvas /<br/>Import… button / paste"] --> VAL["Validate<br/>type, size, quota"]
    VAL --> HASH["SHA-256 in worker"]
    HASH --> MISS["Server: missing?"]
    MISS -->|"yes"| CHUNK["Chunked, resumable upload<br/>8 MB chunks, 3 parallel"]
    MISS -->|"no (dedup)"| IMP
    CHUNK --> IMP["Import<br/>(convert, conemap, SolidMesh check)"]
    IMP --> WSW["Write to workspace (if linked)"]
    IMP --> DB["Asset database"]
```

- **Dropzone:** amikor egy fájlt a canvas fölé húznak (DOM drag eseményeket a JS-héj továbbítja), az ImGui
  egy teljes képernyős dropzone-réteget rajzol, célterületekkel (pl. „Import to /assets/models”).
  A felület így végig egységes, ImGui-alapú.
- **Upload Manager panel:** fájlonkénti folyamatjelző, sebesség, hátralévő idő, szüneteltetés, megszakítás,
  újrapróbálás, összesítő folyamatjelző.
- Szerveroldal: feltöltési munkamenet → darabok → befejezés (a szerver ellenőrzi a hash-t). A félbemaradt
  munkameneteket a szerver lejárat után törli.

### 12.6 Renderelés ritkítása (csak a szerkesztőben)

- A viewport és az ImGui külön textúrába renderel, csak érvénytelenítéskor; minden képkockában csak a
  kompozitálás fut. Ha semmi nem változott, a szerkesztő nem kér új canvas-textúrát, és a böngésző az előző
  képet mutatja.
- A panelek `RedrawPolicy`-je szabja meg, mikor kell újrarajzolni őket (bemenetre, időzítve, folyamatosan).
- **Play módban** a viewport minden képkockában renderel, ahogy a kész játék is.
- Megvalósítás (M3): képkocka csak bemenet, szerkesztőesemény, aszinkron GPU-válasz (picking, statisztika),
  futó kamera-repülés, `Continuous` panel vagy Play mód esetén épül; üresjáratban sem `NewFrame`, sem
  felületkérés nincs. A viewport-kép csak akkor renderelődik újra, ha a jelenet, a fények, a kamera, a
  kijelölés, a nézetbeállítások vagy a méret változott.

---

## 13. Szerver: app szolgáltatás és perzisztencia

### 13.1 Technológia

- **Node.js + TypeScript**, Fastify. **React és Angular nélkül.**
- Szerveroldali oldalak **EJS** sablonokkal: bejelentkezés, regisztráció, projektlista, fiók, súgó. A szerkesztő
  egy EJS-oldal, amely a WASM alkalmazást tölti be.
- Kliensoldali kód: kis, keretrendszer nélküli TypeScript modulok (esbuild).
- Adatelérés: `pg` és repository osztályok; SQL migrációk, amelyek nevei a `migrations.txt`-be kerülnek.
- Statikus fájlok: előtömörítés (Brotli), `application/wasm`, COOP/COEP fejlécek, hash-elt fájlnevek.

### 13.2 Cserélhető hitelesítés

```mermaid
classDiagram
    class IAuthProvider {
        <<interface>>
        +Id() string
        +Begin(request) AuthStep
        +Complete(request) VerifiedIdentity
    }
    class PasswordAuthProvider {
        <<email and password, argon2id>>
    }
    class OidcAuthProvider {
        <<later: GitHub, Google>>
    }
    class SessionService {
        +Create(userId) Session
        +Revoke(sessionId)
    }
    IAuthProvider <|.. PasswordAuthProvider
    IAuthProvider <|.. OidcAuthProvider
    PasswordAuthProvider --> SessionService
    OidcAuthProvider --> SessionService
```

- Egy felhasználóhoz több azonosító (identity) tartozhat; a munkamenet független a bejelentkezés módjától.
  Egy új szolgáltató (GitHub, Google) egy új `IAuthProvider` implementáció és egy regisztráció.

### 13.3 Mit jelent a „mentés” (revízió)

Egy **mentés** (korábbi nevén revízió) a teljes projekt munkapéldányának **megváltoztathatatlan pillanatképe**:
minden fájl (kód, shaderek, jelenetek, assetek, beállítások) egy adott időpontban.

- Tárolás: egy **manifeszt** (útvonal → tartalom-hash lista, maga is blob) és metaadatok (típus, motorverzió,
  időpont, megjegyzés).
- A fájltartalmak blobként, hash alapján egyszer tárolódnak; két mentés csak a különbségek blobjait foglalja.
- Típusok és korlátok: `autosave` (1, felülírva), `manual` (legfeljebb 5), `system` (1, főverzió-frissítés előtt).
- A hot buildek nem igényelnek mentést: közvetlenül a munkapéldány tartalom-hash-eiből fordulnak.

### 13.4 Adatmodell

```mermaid
erDiagram
    USER ||--o{ USER_IDENTITY : "signs in with"
    USER ||--o{ SESSION : has
    USER ||--o{ PROJECT : owns
    PROJECT ||--o{ PROJECT_SAVE : has
    PROJECT ||--o{ BUILD : has
    PROJECT ||--o{ UPLOAD_SESSION : has
    BLOB ||--o{ PROJECT_SAVE : "manifest of"
    BLOB |o--o{ BUILD : artifact

    USER {
        uuid id PK
        text email
        timestamptz created_at
        bigint storage_quota_bytes
    }
    USER_IDENTITY {
        uuid id PK
        uuid user_id FK
        text provider
        text subject
        text secret_hash
    }
    SESSION {
        uuid id PK
        uuid user_id FK
        timestamptz expires_at
    }
    PROJECT {
        uuid id PK
        uuid owner_id FK
        text name
        text engine_version
        timestamptz updated_at
    }
    PROJECT_SAVE {
        uuid id PK
        uuid project_id FK
        text kind
        text label
        bytea manifest_hash FK
        text engine_version
        timestamptz created_at
    }
    BLOB {
        bytea hash PK
        bigint size_bytes
        timestamptz created_at
    }
    BUILD {
        uuid id PK
        uuid project_id FK
        text kind
        text engine_version
        text status
        int priority
        bytea input_manifest_hash
        bytea artifact_hash FK
        timestamptz queued_at
        timestamptz finished_at
    }
    UPLOAD_SESSION {
        uuid id PK
        uuid project_id FK
        bytea expected_hash
        bigint size_bytes
        int received_chunks
        timestamptz expires_at
    }
```

- **`timestamptz`** (PostgreSQL „timestamp with time zone”): egy UTC időpillanatot tárol **mikroszekundumos**
  pontossággal, 8 bájton (belül egy 64 bites egész szám, mikroszekundumok egy rögzített kezdőpont óta). Fogalmilag
  egy Unix-időbélyeg mikroszekundumos pontossággal; `extract(epoch from …)` adja vissza másodpercben. Előnye a
  sima `bigint`-tel szemben: dátumaritmetika, indexelhetőség és egyértelmű UTC-kezelés. Az API JSON-ban
  ISO 8601 UTC formában adja vissza (pl. `2026-12-27T10:40:00.000Z`).
- **Blob szemétgyűjtés:** rendszeresen (mark & sweep) törlődnek azok a blobok, amelyekre sem mentés-manifeszt,
  sem build, sem aktív feltöltés nem hivatkozik (türelmi idővel a folyamatban lévő mentések miatt).

### 13.5 API vázlat

| Metódus | Útvonal | Leírás |
|---|---|---|
| `GET` | `/`, `/browser-check`, `/login`, `/register`, `/projects`, `/account` | EJS oldalak (a `/browser-check` a böngésző képességeit ellenőrzi) |
| `GET` | `/editor/{projectId}` | a szerkesztő betöltése |
| `POST` | `/api/auth/{provider}/begin`, `/complete`; `/api/auth/logout` | hitelesítés |
| `GET` | `/api/me`, `/api/limits` | a bejelentkezett felhasználó, kvóta és korlátok |
| `GET`, `POST`, `DELETE` | `/api/projects[/{id}]` | projektek (más projektje: 404) |
| `GET` | `/api/projects/{id}/saves` | mentések listája |
| `PUT` | `/api/projects/{id}/saves/autosave` | autosave felülírása |
| `POST` | `/api/projects/{id}/saves` | manuális mentés (`replace`: törlendő mentés; 409 `save_limit`, 409 `missing_blobs`) |
| `GET` | `/api/projects/{id}/saves/{saveId}/manifest` | a mentés manifesztje |
| `DELETE` | `/api/projects/{id}/saves/{saveId}` | mentés törlése |
| `POST` | `/api/projects/{id}/blobs/missing` | mely hash-ek hiányoznak (a nem igazolt blob is hiányzónak számít) |
| `PUT` | `/api/projects/{id}/blobs/{hash}` | kis blob (≤ 8 MiB) feltöltése egyben, hash-ellenőrzéssel |
| `GET` | `/api/projects/{id}/blobs/{hash}` | blob letöltése (immutable cache; csak ha a projekt egy mentése hivatkozik rá) |
| `POST` | `/api/projects/{id}/uploads` → `PUT /api/uploads/{id}/chunks/{n}` → `POST /api/uploads/{id}/complete` (`GET` állapot, `DELETE` megszakítás) | darabolt (4 MiB), folytatható feltöltés, sorrendben |
| `POST` | `/api/projects/{id}/builds` | fordítás kérése |
| `GET` | `/api/builds/{id}`, `/api/builds/{id}/events` (SSE) | állapot |
| `GET` | `/api/engine/versions` | támogatott motorverziók |
| `GET` | `/healthz` | Installer egészség-ellenőrzés |
| belső | `/internal/compiler/next`, `/internal/compiler/{buildId}/result` | csak a belső hálózatról, megosztott titokkal |

---

### 13.6 Megvalósítás (M4)

- `server/`: Node.js 26.15.1 (pontosan rögzítve: `server/.node-version`, `package.json`, a Dockerfile image-tagje és digestje; a CI ellenőrzi, hogy egyeznek; a verzióváltás külön karbantartási feladat) + TypeScript, Fastify 5, EJS, `pg`; jelszó-hash: Node beépített `argon2id`-ja
  (m = 19 MiB, t = 2, p = 1). Migrációk: `server/migrations/` (`migrations.txt` az Installernek); a szerver
  induláskor alkalmazza őket (advisory lock, fájlonként egy tranzakció).
- Tárolás: blobok a kötetben, `objects/ab/cd/<sha256>`; írás ideiglenes fájlba, hash-elés közben, majd
  átnevezés. A szemétgyűjtés (15 percenként) és a regisztrálás egy zár alatt fut, így frissen feltöltött
  blob nem tűnhet el a mentés előtt.
- A szerkesztő oldala: a szerver a buildelt `index.html`-t olvassa be, az útvonalakat a `/editor-app/`
  alá írja át, és a motor szkriptje elé beilleszti a projekt adatait (`window.verteronProject`) és a hidat
  (`/static/js/editor-bridge.js`). A szerkesztő önállóan (híd nélkül) a demójelenettel indul.
- **Híd (C++ ↔ JS):** a munkapéldány a MEMFS `/project` mappája (a `preRun` tölti fel a legutóbbi mentésből);
  a C++ kéréseket küld (`save`, `restore`, `import_files`, `workspace_*`, `open_code`, `export_zip`, …), és
  minden képkockában átveszi az eseményeket (`saved`, `saves`, `upload`, `files_changed`, `workspace`, …).
  A rejtett lapon nincs képkocka, ezért a JS a `Module._vt_editor_autosave_now()` exportot hívja.
- Jelenetfájl: `scenes/main.vtscene` (JSON, `verteron.scene` v1; entitásonként a komponensek reflexióval,
  az asset-hivatkozások a katalógus stabil neveivel). A projekt OBJ-jei (`assets/**.obj`) automatikusan
  importálódnak; újraimportáláskor a hivatkozások név szerint frissülnek.
- Telepítés: minden konténer saját aldomaint kap, a Verteron a saját aldomainjét (`<subdomain>`), a gyökérútvonalon.
  (A szerver ismer egy opcionális `BASE_PATH`-ot alútvonalas proxyhoz, alapértéke `/`; a telepítés nem
  használja.)

---

## 14. Szerver: fordító szolgáltatás

- Állandóan futó konténer, N párhuzamos fordítóval; az Installerből felfüggeszthető és újraindítható.
- Nincs adatbázis- és internet-elérése; a feladatokat az `app` belső végpontjáról kéri le.
- A támogatott (2) főverzió SDK-ja a GitHub release-ből telepítve, rögzített Emscripten-verzióval.
- Feladatsor Postgresben: prioritás (`hot` > `export`), felhasználónként 1 futó és 1 várakozó hot build
  (az újabb lecseréli a várakozót), az exportoknak napi kvótájuk van, a lease lejárata után a feladat visszakerül a sorba.
- Folyamat: **sanitizer → korlátozott fordítás** (`-nostdinc`, engedélyezett include-utak) → fordítási
  egységenkénti cache → link → **import-ellenőrzés** → `wasm-opt` (export).
- A fordítási cache méretkorlátos (LRU), a régi bejegyzések törlődnek.

---

## 15. Biztonság

| Fenyegetés | Védelem |
|---|---|
| Rosszindulatú C++ fordításkor | 3 réteg: sanitizer (`#embed`, `.incbin`, `asm`, abszolút és `..` útvonalak, `EM_JS`/`EM_ASM`, `thread_local`), korlátozott fordítóbeállítások, homokozó konténer (nincs hálózat, csak olvasható fájlrendszer, `cap_drop: ALL`, `no-new-privileges`, mem/CPU/pids korlát) |
| Rosszindulatú WASM futásidőben | import-ellenőrzés (csak a motor API-ja), a böngésző homokozója; egy projekt kódja csak a tulajdonosa szerkesztőjében fut |
| API | munkamenet-süti (`HttpOnly`, `Secure`, `SameSite=Strict`; az adatbázisban csak a token SHA-256-ja), CSRF-token (a munkamenet-token HMAC-je, `x-csrf-token` fejléc vagy `_csrf` mező), idegen `Origin` → 403, rate limiting a bejelentkezésen és a regisztráción, jogosultság-ellenőrzés (más projektje 404) |
| Feltöltések | méret- és kvótakorlát, hash-ellenőrzés írás közben, típusellenőrzés importáláskor |
| Blobok kitalálása (tartalom-címzés) | **birtoklás igazolása:** egy hash-re csak akkor lehet mentésben hivatkozni, ha a felhasználó 24 órán belül feltöltötte (`blob_grants`) vagy a saját mentései már hivatkoznak rá; a `missing` a nem igazolt blobot hiányzónak mondja, így a létezése nem derül ki; letölteni csak a projekt mentéseiben szereplő blobot lehet |
| Oldalak | COOP/COEP/CORP minden válaszon, szigorú CSP (a szerkesztő oldalai kivételével), `nosniff`, nyílt átirányítás ellen csak az alkalmazás saját útvonalai |
| Helyi fájlrendszer | csak a felhasználó által, gombnyomásra kiválasztott mappa |
| Belső fordító-végpont | csak a belső hálózatról, megosztott titokkal |

---

## 16. Verziókezelés és kompatibilitás

### 16.1 SemVer és a kompatibilitás hatóköre

- **patch:** hibajavítás. **minor:** új API, a régi `[[deprecated]]`. **major:** törés, ha a hatékonyság megkívánja.
- A kompatibilitás hatóköre: az SDK forráskód-API-ja (ABI nem kell, mert a játék újrafordul), a motor
  shader-könyvtárának szerződése, a projektfájl-formátumok.

### 16.2 Motorverzió és projekt

- A projekt rögzíti a motorverzióját; a minor és patch frissítés egy kattintás.
- A major frissítés előtt **rendszermentés** készül, utána migráció és jelentés következik.
- **2 hosztolt főverzió.** A régebbi projektek migrálás után szerkeszthetők; az exportált játékokat ez nem érinti.
  Az összes korábbi SDK a GitHub release-ekben elérhető marad, így a régi verziók offline továbbra is fordíthatók.
- Az Emscripten-verzió főverziónként rögzített.

### 16.3 Projektadat-migráció

Láncolt, egyirányú migrációs lépések formátumonként és komponensenként (a felhasználó saját komponenseire is),
régi mintafájlokkal tesztelve.

---

## 17. Build, CI, kiadás, telepítés

```mermaid
flowchart LR
    PUSH["push / PR"] --> NAT["Native build (Dawn)"]
    NAT --> T1["tests_no_gpu"]
    NAT --> T2["tests_gpu (SwiftShader)"]
    PUSH --> WEB["WASM build"] --> T3["tests_web (headless Chromium)"]
    PUSH --> SRV["server tests"]
    NIGHT["nightly"] --> SOAK["soak tests (memory plateau)"]
    STAG["tag sdk-vX.Y.Z"] --> SDKP["SDK package"] --> SREL["GitHub Release (SDK):<br/>verteron-sdk-X.Y.Z.tar.gz, SHA256SUMS"]
    TAG["tag vX.Y.Z"] --> IMG["Docker images: verteron, verteron-compiler<br/>(compiler image embeds the SDK)"]
    SREL -. "SDK download at image build" .-> IMG
    IMG --> REL["GitHub Release (editor):<br/>deploy.json, compose, image.tar.gz,<br/>image-compiler.tar.gz, migrations.txt, SHA256SUMS"]
```

A telepítéshez **Installer ≥ 0.4.0** kell. A `deploy.json` vázlata:

```json
{
  "schemaVersion": 2,
  "name": "verteron",
  "images": [
    { "name": "verteron",          "asset": "image.tar.gz" },
    { "name": "verteron-compiler", "asset": "image-compiler.tar.gz" }
  ],
  "mainService": "app",
  "services": { "compiler": { "health": "docker", "timeoutSeconds": 180, "optional": true } },
  "compose": { "file": "docker-compose.deploy.yml", "projectName": "verteron" },
  "port": { "default": 2580, "env": "PORT" },
  "health": { "path": "/healthz", "timeoutSeconds": 120, "versionField": "version" },
  "database": { "required": true, "engine": "postgres", "urlEnv": "DATABASE_URL",
                "urlTemplate": "postgresql://{user}:{password}@{host}:{port}/{database}",
                "defaultDatabase": "verteron", "defaultUser": "verteron" },
  "volumes": [
    { "name": "blobs", "description": "Project files and build artifacts", "mountPath": "/data/blobs" },
    { "name": "compile_cache", "description": "Compiler object cache", "mountPath": "/cache", "backup": false }
  ],
  "keep": 3
}
```

- A `compiler` csak egy belső hálózaton van, a `db` hálózathoz csak az `app` csatlakozik (a szerződés is így írja elő).
- A port (2580) javaslat; a szerveren már foglalt a 2567 és a 2570.

---

## 18. Játékexport és saját hosztolás

**File > Export game (.zip)** a szerkesztőben: a C++ a jelenlegi jelenetet a munkapéldányba írja, a bridge
letölti a lejátszót az app szolgáltatásból (`/player-app/`), és a böngészőben állítja össze a ZIP-et
(`server/src/export/gamePackage.ts`, a `vt export` is ezt használja):

```
<Game>/index.html          a lejátszó oldala (<meta name="verteron-package" content="game.pak">, cím = a játék neve)
<Game>/index.js, index.wasm, brand/   a lejátszó (build/web-release/runtime)
<Game>/game.pak            project.json + scenes/ + assets/ + build/game.wasm (a forrás nem kerül bele)
<Game>/HOSTING.md          követelmények és szerverpéldák (nginx, Apache, Caddy, Netlify/Cloudflare)
<Game>/serve.py            helyi tesztszerver COOP/COEP fejlécekkel
```

- **`game.pak`** (`engine/asset/GamePackage.h`): `VTPAK001`, fájltábla (relatív, biztonságos útvonalak,
  határ- és duplikátum-ellenőrzés), majd az adatok; egyetlen letöltés folyamatjelzéssel. A
  **`project.json`** (`verteron.game`, 1. verzió): név, jelenet, modul (ha van), az exportáló verzió.
- **Lejátszó** (`runtime/PlayerApp`): a shell a `main()` előtt letölti a csomagot (`/game.pak`), a
  lejátszó kibontja `/project` alá, importálja a modelleket (`ProjectAssets`, közös a szerkesztővel),
  betölti a modult a háttérben minden szálra, majd a jelenetet, és az aktív `Camera`-ból rajzol; a
  billentyűzet a játéké. Csomag nélkül a motor demóját mutatja (rögzített lépés, CI-képek).
- **Játéknézet a szerkesztőben:** Play módban (és szüneteltetve) a viewport az aktív kamerán át néz
  (*Game camera* kapcsoló), a gizmók és a kijelölés ennek mátrixaival dolgoznak, a szerkesztőkamera
  addig nem mozdul. A kamerák kis frustummal látszanak a nézetben (*Icons*), és onnan kijelölhetők.
- **Hosztolás:** HTTPS (vagy localhost), `Cross-Origin-Opener-Policy: same-origin`,
  `Cross-Origin-Embedder-Policy: require-corp` (szálak), `application/wasm`, ajánlott tömörítés. A GitHub
  Pages nem tud saját fejlécet küldeni. Ha a WebGPU nem érhető el, hibaoldal jelenik meg útmutatóval (pl.
  Linuxon a `chrome://flags` beállítás).

---

## 19. Tesztelés

| Csomag | Lefedettség |
|---|---|
| `tests_no_gpu` | core, ECS, reflexió, szerializálás, migrációk, preprocesszor (`#ifndef`, almappák, include-feloldás), OBJ/MTL importálás, SolidMesh-építés és zártság-ellenőrzés |
| `tests_gpu` | GPU-erőforrások, késleltetett törlés, culling, CBT, transzformáció-propagálás, conemap, árnyalási modellek (referenciaképek) |
| `tests_web` | WASM betöltés, WebGPU, szálak, modulbetöltő (betöltés és kirakás minden szálon) |
| `tests_server` | API, mentéskorlátok, blob szemétgyűjtés, feltöltési munkamenetek, hitelesítési szolgáltatók |
| `tests_compiler` | sanitizer-korpusz, import-ellenőrzés, korlátok |
| **Soak (éjszakai)** | órákig tartó ciklusok: jelenetváltás, 1000+ hot reload, Play/Stop, feltöltések — a CPU-, GPU- és szerveroldali memóriának platót kell mutatnia |
| Szerződéstesztek | minden `IPhysicsWorld`, `IAuthProvider`, `IShadingModel` implementáció ugyanazon a tesztcsomagon fut (Liskov) |

---

## 20. Ütemterv

| Mérföldkő | Tartalom |
|---|---|
| **M0 — Váz** | repó, CMake (WASM + natív), CI, platformréteg, WebGPU, fő ciklus, háromszög |
| **M1 — Mag** | memória (arénák, követés), job system, ECS, reflexió, CommandQueue, asset-rendszer (OBJ/MTL), **modulbetöltő prototípus** |
| **M2 — GPU-jelenet és renderer** | GPU-jelenet, transzformáció-propagálás, culling, indirect draw, Blinn-Phong, árnyékok, preprocesszor, cone step mapping |
| **M3 — Szerkesztő** | panelrendszer, Verteron téma ([VisualDesign](design/VisualDesign.md)), Viewport, Outliner, Details, gizmók, undo/redo, Play mód, ritkítás |
| **M4 — Perzisztencia** | `app` (Fastify, EJS), hitelesítés, projektek, mentések és autosave, blobok, feltöltő modul, munkamappa, Monaco |
| **M5 — Játékkód** | SDK, `compiler`, sanitizer, saját modulbetöltő, hot reload, SDK release |
| **M6 — Export és telepítés** | runtime, export, `HOSTING.md`, release-folyamat, első telepítés (`v0.1.0`) |
| **M7 — Haladó GPU** | CBT tesszeláció, SolidMesh-szerkesztés, Geommod-görbék és -felületek |
| **M8 — Játékfunkciók** | játék UI, fizika (Jolt), animáció, részecskék |
| **M9 — GPU-szimulációk** | részecskék, ruha, puha testek (`IGpuSimulation`), csatolás a Jolttal |

---

## 21. Nyitott döntések és kutatási kockázatok

| # | Téma | Állapot / javaslat |
|---|---|---|
| R1 | Saját modulbetöltő (relokáció, szálankénti táblák, teljes kirakás) | **prototípus kész (M1)**: relokáció, saját heap és verem, teljes kirakás, táblaslot-újrahasznosítás, import-allowlist, trapkezelés ([11.4.1](#1141-a-prototípus-eredményei-m1)); a szálankénti példányosítás az M5-ben |
| R2 | SolidMesh nagy hálózatokon; a nem zárt hálózatok kezelése; GPU-s szerkesztőműveletek | prototípus és mérés az M7 előtt |
| R3 | CBT + SolidMesh: a szomszédsági buffer származtatása | prototípus az M7-ben |
| R4 | GPU-szimulációk (XPBD vagy AVBD) csatolása a Jolttal | kutatás az M8–M9 között |
| D1 | Revíziók → mentések | eldöntve: 1 autosave, legfeljebb 5 manuális, 1 rendszermentés |
| D2 | Autosave időköz | javaslat: 2 perc, projektbeállításban módosítható |

---

## 22. Fejlesztési lehetőségek

- **Hang** (a megvalósítás akkor kerül eldöntésre).
- **Mobil böngészők.**
- **CSM és tesszeláció dinamikus váltása:** a **távoli**, kevésbé részletes testek tesszelálva (CBT), a **közeli**,
  részletgazdag felületek cone step mappinggel vagy más ray-marching technikával jelennek meg.
- Az Installer image-letöltésének optimalizálása: változatlan (azonos digestű) image-et ne kelljen újra letölteni.
- WebGL2 fallback; teljes Firefox és Safari támogatás; natív segédprogram a fájlszinkronhoz.
- Node-alapú vizuális szerkesztő.
- OAuth-bejelentkezés (GitHub, Google) — a hitelesítési modul már előkészített.
- Saját szerkesztőpanelek a játékmodulokból.
- Microfacet és PBR árnyalás — az árnyalási modell interfésze már előkészített.
- Képkockánkénti feltöltési ring (staging ring a `queue.writeBuffer` helyett): csak akkor, ha mérés szerint a
  `writeBuffer` szűk keresztmetszet; a delta-feltöltés ma is csak a változott tartományokat küldi.
- Hálózati többjátékos mód; közös, valós idejű szerkesztés; fordítás a kliensen.

---

## 23. Megfeleltetés a thesis architektúrájával

| Thesis | Verteron |
|---|---|
| `IGraphicsApp` + `MyApp` | `IGraphicsApp` + `EngineApp` / `EditorApp` / `RuntimeApp`, kompozíciós gyökérrel |
| `CommandQueue` / `ICommand` | megmarad; + `IUndoableCommand`, aréna-allokáció |
| `SceneManager` + `ISceneObject` | ECS + GPU-n tárolt jelenet |
| `OpenGLRendererVisitor` | render graph + GPU-vezérelt rajzolás |
| `ImGuiVisitor` | reflexió-alapú *Details* panel, `IEditorPanel` regisztráció |
| `ShaderManager` + GLSL modulok | WGSL preprocesszor (`#ifndef`, almappák), aszinkron pipeline-cache |
| `TextureManager` / `MaterialManager` | asset-rendszer, handle-ök, késleltetett törlés |
| `RayMarchedModel`, `ConeStepMapping`, `LinearSearch` | anyagszintű `relief` funkció, WGSL modulok |
| `ConemapGenerator` | compute shader importáláskor |
| SSBO-s debug, debug shaderek | Viewport debug-módok, aszinkron visszaolvasás |
| Geometry shaderek | compute + indirect draw |
| tinyobjloader | OBJ/MTL importáló (alapértelmezett formátum) |
| *Geommod*: Bézier, B-spline görbék és felületek | `engine/geometry` + `engine/shaders/geometry`, CBT tesszelációval |
