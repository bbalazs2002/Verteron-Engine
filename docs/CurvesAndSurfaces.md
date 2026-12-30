# Görbék és felületek (Geommod) — terv

> Állapot: **kiadva a v0.2.0-ban** (2026-12-29: G1–G5 kész, SDK 0.3.0; a továbbfejlesztési lehetőségek a [12. fejezetben](#12-továbbfejlesztési-lehetőségek); a döntések a [11. fejezet](#11-kockázatok-és-nyitott-kérdések) végén). Az M7 első része; a CBT-tesszeláció és a SolidMesh-szerkesztés külön terv.
> Kapcsolódó fejezetek: [Architecture 8.2](Architecture.md#82-görbék-és-felületek-a-geommod-alapján),
> [6.3 (CBT)](Architecture.md#63-adaptív-tesszeláció-concurrent-binary-tree-cbt).
> Referencia: `reference/Geommod_Beadendo_2` (a továbbiakban: *Geommod*).

## 1. Cél és hatókör

A Verteronban a parametrikus görbék és felületek **szerkeszthető, menthető, exportálható jelenetelemek**
legyenek, és a játék is használhassa őket: utakhoz, pályákhoz, kamera-útvonalakhoz és procedurális
geometriához.

**Benne van:**
- Görbék: Bézier, B-spline (tetszőleges fokszám, clamped és zárt/periodikus), racionális (NURBS) súlyokkal,
  törött vonal (Geommod *DiscreteCurve*).
- Felületek: Bézier-felület és tenzorszorzat B-spline/NURBS-felület.
- Interpoláció: görbe pontsoron át (B-spline) és felület pontrácson át (Bézier, B-spline).
- Műveletek: kiértékelés, derivált, normális, ívhossz, fokszámemelés, kettévágás (de Casteljau),
  csomóbeszúrás (Boehm), legközelebbi pont.
- GPU-s kiértékelés compute shaderben: a felület a meglévő mesh-pool rendes hálója lesz, így a culling,
  az árnyék, a megvilágítás, a kijelölés és az export külön munka nélkül működik.
- Szerkesztő: létrehozás, kontrollpontok mozgatása a viewportban, Details panel, műveletek, visszavonás.
- Procedurális használat: profil kihúzása görbe mentén (út, cső), görbén haladó entitás (`PathFollower`).

**Nincs benne (később vagy máshol):**
- Adaptív (CBT) tesszeláció. Ebben a tervben a felület rögzített felbontású rácsot kap; a CBT ennek helyére
  lép egy közös interfészen át ([7. fejezet](#7-kapcsolat-a-cbt-vel)).
- Trimmelt NURBS-felületek, felületek közötti folytonossági kényszerek (G1/G2 foltillesztés),
  Coons-foltok, subdivision felületek.
- Görbék importja külső formátumból (SVG, IGES, STEP).

## 2. A referencia áttekintése

| Geommod-elem | Mit tud | Mit veszünk át |
|---|---|---|
| `BezierCurve` (C++ + `BezierCurve.glsl`) | Bernstein-kiértékelés, fokszámemelés, vágás de Casteljau-val; a `Reduce` nincs megvalósítva | az algoritmusokat; a `Reduce` helyett legkisebb négyzetes fokszámcsökkentés (G4, opcionális) |
| `BSpline` (C++ + `BSpline.glsl`) | csak harmadfokú, clamped; csomóintervallum bináris kereséssel, nem nulla bázisfüggvények (NURBS Book A2.2) | a WGSL-kiértékelés szerkezetét (`FindKnotSpan`, `BasisFuns`), tetszőleges fokszámmal és súlyokkal |
| `BSplineInterpolation.h` | centripetális paraméterezés, Cox–de Boor, csomóvektor, Thomas-algoritmus | a paraméterezést; a lineáris rendszert újraírjuk (lásd lent) |
| `BezierSurface` (C++ + `BezierSurface.glsl`) | pont, parciális deriváltak, normális; a csúcsshader minden képkockán újraszámolja a rácsot | az algoritmust; a kiértékelés compute-ba kerül, és csak változáskor fut |
| `BezierSurfaceInterpolation.h` | globális Bézier-interpoláció pontrácsra (Eigen, teljes LU), húrhossz vagy egyenletes paraméterezés, három tesztrács | az algoritmust saját kis LU-val (double), és a tesztrácsokat regressziós tesztnek |
| `DiscreteCurve` | törött vonal | `Polyline` típusként |
| Kijelölés, GUI (ImGui), világítás | a szerkesztő megoldja | — (a Verteron saját rendszerei) |

**Javítandó pontok, amelyeket olvasás közben találtam** (a port nem veszi át őket változatlanul; mindegyikre
teszt készül):
- **B-spline-interpoláció:** a csomóvektor `U[p+1..N-1] = t[1..N-p-1]`, a mátrix sorai viszont az
  `N_{i-1}, N_i, N_{i+1}` oszlopokat töltik ki. Az `U_{i+p} = t_i` miatt viszont a `t_i`-ben nem nulla
  függvények `N_i … N_{i+2}`, vagyis a sávok egy oszloppal eltolódnak, és a görbe nem megy át a pontokon.
  Az algoritmus hű Python-másolatával mérve egy 6 pontos síkbeli pontsoron a legnagyobb eltérés 7,6
  egység, egy 10 pontos spirálon 1,3 egység (centripetális paraméterezés, harmadfok). A port a *The NURBS Book* A9.1 algoritmusát követi: átlagolt csomók (Schoenberg–Whitney
  feltétel), sávos LU (sávszélesség `p`), tetszőleges fokszám. A teszt a reziduumot méri: a görbe
  távolsága a bemeneti pontoktól `< 1e-4`.
- **Bézier-felület interpolációja:** a fokszám a pontok száma mínusz egy, a rendszer pedig 8–10 pont fölött
  rosszul kondicionált (Runge-jelenség, túllövés; a referencia saját `getOvershootTestGrid` tesztje ezt
  mutatja). A port double-ben számol, 12×12 pontnál nagyobb rácsot elutasít, és a szerkesztő a
  B-spline-felület interpolációját ajánlja alapértelmezésként.
- **Bernstein-kiértékelés:** a `binomialCoeff · ipow` alak nagy fokszámnál pontatlan. A Bézier a
  kiértékelésben egy `[0…0, 1…1]` csomóvektorú B-spline, így a GPU és a CPU is a stabil Cox–de Boor
  (A2.2) utat használja; a CPU double-ben számol.
- **Felületnormális:** a `normalize(cross(T_v, T_u))` elfajuló pontban (összeeső kontrollpontok, pólus)
  NaN-t ad. A port ilyenkor a szomszédos rácspontok különbségéből számol tartaléknormálist.

## 3. Döntések

| # | Döntés | Indok |
|---|---|---|
| D1 | **Homogén kontrollpontok mindenhol** (`vec4`: xyz·w, w), a racionális eset nem külön típus | a NURBS szinte ingyen jön (pontos kör, ív); a Geommod is `vec4`-et tárol |
| D2 | **Egy általános B-spline mag**; a Bézier egy speciális csomóvektor (`[0…0, 1…1]`), de saját gyors úttal | kevesebb kód és teszt; a Bézier-specifikus műveletek (de Casteljau) megmaradnak |
| D3 | A görbék és felületek **asset-fájlok** (`assets/**/*.vtcurve`, `*.vtsurface`, JSON) | a kontrollpontok száma változó, egy ECS-komponens viszont fix méretű POD; így a meglévő asset-név, fájlszinkron, hot reload és `game.pak` működik |
| D4 | **A felület hálója a `GpuMeshPool`-ban él**, és `MeshRenderer` hivatkozik rá (név: a fájl projektútvonala, például `assets/hills/Hill.vtsurface`) | az egész GPU-vezérelt út (culling, Hi-Z, árnyék, picking, anyagok, relief) újrahasznosul |
| D5 | **Kiértékelés compute shaderben, csak változáskor**; a CPU a kontrollpontokat tölti fel | GPU-first; nincs képkockánkénti újraszámolás, mint a Geommod csúcsshaderében |
| D6 | **CPU-oldali referencia-kiértékelő double-ben** (`engine/geometry/curves/`) | tesztek, interpoláció, ívhossz-tábla, játéklogika (`PathFollower`), a GPU-eredmény ellenőrzése |
| D7 | **Befoglaló gömb a kontrollpoligonból** (konvex burok tulajdonság, NURBS-nél pozitív súlyokkal) | konzervatív a cullinghoz, és nem kell GPU-visszaolvasás |
| D8 | **A görbe képernyőtérben vastagított vonal** (szegmensenként egy instanced quad); a „testes” görbe a kihúzott háló | a WebGPU vonalprimitívje 1 pixeles; a vastagság pixelben megadható |
| D9 | Fokszám-korlát: **15** (görbe és felület irányonként, Bézier és B-spline egyaránt); rács ≤ 256×256 felületenként; görbe ≤ 4096 minta | fix méretű WGSL-tömbök (16 elem), korlátos memória; a 12×12-es Bézier-interpoláció (fokszám 11) is belefér |

## 4. Adatmodell

### 4.1 Asset-fájlok

```json
{
  "format": "verteron.curve", "version": 1,
  "kind": "bspline",
  "degree": 3,
  "closed": false,
  "points": [[0, 0, 0, 1], [2, 1, 0, 1], [4, 0, 2, 1], [6, 0, 0, 1]],
  "knots": null,
  "samples": 128,
  "interpolated": null
}
```

- `kind`: `bezier`, `bspline` vagy `polyline`. A `points` homogén (`w` = súly, alapértelmezés 1), és a
  fájlban **nem** szorozzuk be a súllyal (`[x, y, z, w]`); a szorzás feltöltéskor történik.
- `knots: null` egyenletes clamped (vagy zárt görbénél periodikus) csomóvektort jelent. Megadva a hossza
  `points + degree + 1`, nem csökkenő sorozat.
- `interpolated`: ha a görbe pontsoron át interpolált, itt vannak a bemeneti pontok és a paraméterezés
  (`{"points": [...], "parametrization": "centripetal", "exponent": 0.5}`; a módok és a további mezők a
  12.1-ben). A szerkesztő ezeket mozgatja, a `points`-t pedig újraszámolja.
- `domain` (opcionális, 12.1): `[a, b]`, a teljes görbe paramétertartománya. Hiányában a csomóvektor saját
  tartománya érvényes.
- A `*.vtsurface` ugyanígy épül fel: `degree: [p, q]`, `closed: [false, false]`, `size: [n, m]`,
  sorfolytonos `points`, `knots: [U, V]`, `resolution: [64, 64]`, `domain: [[a, b], [c, d]]` (bármelyik
  lehet `null`) és `interpolated` (pontrács; a paraméterezés mezői irányonként `[u, v]` párok is lehetnek).
- Az olvasó a jelenetfájlhoz hasonlóan tűrő: ismeretlen mezőt figyelmeztetéssel kihagy, hibás fájlt
  elutasít (a hibát a Content Browser és az Output Log mutatja).

### 4.2 Asset-nevek és katalógus

A `ProjectAssets` mintájára egy `ProjectGeometry` osztály importálja az `assets/` alatti `.vtcurve` és
`.vtsurface` fájlokat:
- egy felület **mesh** lesz a fájl projektútvonalával (`assets/hills/Hill.vtsurface`) mint névvel (a
  `MeshRenderer.mesh` erre hivatkozik, és az anyag ugyanúgy választható);
- egy görbe új `AssetKind::Curve` asset lesz ugyanígy (`assets/track/Main.vtcurve`), saját
  GPU-mintabufferrel és CPU-oldali kiértékelővel (`GeometryLibrary`: NURBS-forma, ívhossz-tábla).

Módosított fájl esetén az asset a helyén frissül: az azonosítója (és a felület mesh-primitívje) megmarad,
így a jelenet hivatkozásai érvényesek maradnak. Törölt fájl esetén az asset és a neve eltűnik. A
`ProjectGeometry` GPU-független (`ISurfaceMeshes` interfészen kapja a felületek mesh-azonosítóit), ezért
natív tesztekkel is ellenőrizhető.

### 4.3 Komponensek

| Komponens | Mezők | Szerep |
|---|---|---|
| `vt::CurveRenderer` | `curve` (asset), `color`, `widthPixels`, `depthTest`, `visibleInGame` | a görbe vonalként (szerkesztőben mindig, játékban kérésre) |
| `vt::CurveSweep` | `curve`, `profile` (`Circle`, `Rectangle` vagy egy profilgörbe), `width`, `height`, `segments`, `uvScale`, `material` | profil kihúzása a görbe mentén: a háló a mesh-poolba kerül, és `MeshRenderer` rajzolja |
| `vt::PathFollower` | `curve`, `speed` (m/s), `distance`, `loop`, `orient` | az entitás a görbén halad ívhossz szerint, és opcionálisan a görbe irányába fordul (kamera-útvonal, pályaelem) |

A felületnek nem kell külön komponens: a háló egy mesh asset, amelyet `MeshRenderer` rajzol. A görbe és a
felület **a saját lokális terében** van, az entitás `LocalTransform`-ja helyezi el.

## 5. GPU-folyamat

```mermaid
flowchart LR
    EDIT["Asset changed<br/>(file, editor command)"] --> CPU["CPU: parse, validate,<br/>knots, interpolation (double)"]
    CPU --> UP["Upload control points<br/>+ knots (storage buffer)"]
    UP --> EVS["Compute: evaluate surface<br/>positions, normals, UVs"]
    UP --> EVC["Compute: sample curve<br/>positions, tangents"]
    EVS --> POOL["GpuMeshPool slice<br/>(vertices; indices once)"]
    EVC --> SAMP["Curve sample buffer"]
    SAMP --> SWEEP["Compute: sweep profile<br/>(rotation-minimizing frames)"]
    SWEEP --> POOL
    POOL --> SCENE["Existing path: culling,<br/>shadows, forward, picking"]
    SAMP --> LINES["Screen-space line pass<br/>(instanced quads)"]
```

- **WGSL-modulok** (`engine/shaders/geometry/`, a meglévő preprocesszorral és `#include`-dal):
  `bspline.wgsl` (csomóintervallum, bázisfüggvények és deriváltjaik, NURBS Book A2.2/A2.3),
  `bezier.wgsl` (de Casteljau, Bernstein), `curve_eval.wgsl`, `surface_eval.wgsl`, `sweep.wgsl`,
  `curve_lines.wgsl`.
- **Mesh-pool bővítés:** `GpuMeshPool::AddProceduralMesh(vertexCount, indexCount, bounds)` foglal egy
  szeletet, és visszaadja az eltolásokat. A vertexbuffer `Storage` használatot is kap, hogy a compute
  közvetlenül `PackedVertex`-et írhasson bele. Az indexek (rács vagy cső topológiája) a CPU-n készülnek,
  egyszer, felbontásváltáskor. Ha a pool buffere megnő (`Generation()` változik), a kiértékelés újrafut.
- **Ütemezés:** egy `GeometryEvaluator` gyűjti a piszkos asseteket, és a képkocka elején, a culling előtt
  egyetlen compute passban értékeli ki őket. A szerkesztő lusta újrarajzolása ezt új képkockának veszi.
- **Pontosság:** a GPU f32-ben számol a lokális térben. A CPU-referencia és a GPU eltérésére a teszt
  `1e-4 · befoglaló méret` tűrést enged meg.
- **Vonalak:** a mintabufferből szegmensenként egy quad készül, csúcsshaderben, képernyőtérben vastagítva,
  kerek illesztéssel. A szerkesztő overlay-passa rajzolja (játékban a forward pass után, ha
  `visibleInGame` be van kapcsolva).

## 6. Szerkesztő

- **Létrehozás:** *Create > Curve* (Bézier, B-spline, kör NURBS-szel, törött vonal) és *Create > Surface*
  (sík folt, domb, B-spline-folt). Ezek egy új asset-fájlt írnak `assets/curves/` vagy `assets/surfaces/`
  alá, és egy entitást a megfelelő komponenssel.
- **Kontrollpontok a viewportban:** a kijelölt görbe vagy felület kontrollpontjai és kontrollpoligonja
  overlayként látszanak (a mostani fény- és kameraikonok mintájára, `SceneIconAt`-szerű találatvizsgálattal).
  - Egy pontra kattintva a Move gizmó a pontot mozgatja. Shift+kattintással több pont jelölhető ki.
  - Interpolált görbénél a bemeneti pontok mozognak, a kontrollpontok pedig levezetettek (halványan
    látszanak).
- **Details panel:** típus, fokszám, zártság, csomóvektor (táblázat, egyenletesítés), súlyok,
  mintaszám vagy felbontás, valamint a műveletek gombjai: fokszámemelés, kettévágás `t`-nél (új asset),
  csomóbeszúrás, pont beszúrása vagy törlése, interpolációvá alakítás és vissza.
- **Visszavonás:** az asset tartalmán dolgozó parancs (előtte–utána pillanatkép a `UndoStack`-be).
  A fájl mentéskor a többi projektfájllal együtt íródik.
- **Megvalósítás (G3):** a műveletek a `vt_core` `CurveEditing` moduljában vannak (minden művelet
  másolaton dolgozik, és csak érvényes eredményt ad vissza); a szerkesztőben a `GeometryEditor` kezeli a
  célpontot (`CurveRenderer`, vagy egy felület mesh-ét mutató `MeshRenderer`), a pontkijelölést és a
  parancsokat. A beépített demó-assetek is szerkeszthetők, de csak memóriában (a Details panel jelzi).
  A csomóvektor egyelőre csak olvasható lista, egyenletesítés gombbal; a soronkénti felületi műveletek
  (sor vagy oszlop beszúrása) későbbre maradnak.
- **Hot reload:** a kívülről (például egy szövegszerkesztőben) módosított `.vtcurve` fájl a munkamappán át
  frissül, ugyanúgy, mint egy OBJ.

## 7. Kapcsolat a CBT-vel

A felület tesszelálását egy kis interfész rejti el:

```cpp
class ISurfaceTessellator {
public:
    virtual ~ISurfaceTessellator() = default;
    virtual void Prepare(const SurfaceAsset& surface, MeshSlice& slice) = 0;           // topology, buffers
    virtual void Evaluate(const wgpu::ComputePassEncoder& pass, const SurfaceAsset& surface,
                          const CameraView* view) = 0;                                 // per change / per frame
};
```

- Ebben a tervben egyetlen megvalósítás készül: `UniformGridTessellator` (rögzített `resolution`).
- A CBT-terv a `CbtTessellator`-t adja hozzá. Az képkockánként, a kamera szerint finomít, és a parametrikus
  tartományt (u, v) osztja fel, ugyanazokkal a WGSL-kiértékelő függvényekkel.
- A görbék és felületek kiértékelő kódja így a CBT-től függetlenül elkészülhet és tesztelhető.

## 8. Játékkód és SDK

- A `CurveSweep`, a `PathFollower` és a `CurveRenderer` beépített motorkomponens, a játékkód az SDK-n át
  olvashatja és írhatja őket (ahogy a `vt::Camera`-t), például a `PathFollower.speed`-et.
- **Görbelekérdezés játékkódból** (G5): új host-függvények (modul-ABI 4; az ABI csak bővül):
  `vt::CurvePoint(curve, distance)`, `vt::CurveTangent(...)`, `vt::CurveLength(curve)` és
  `vt::CurveClosest(curve, point)`, a CPU-referencián át. A modulok nem kapnak közvetlen
  memóriahozzáférést az assethez.
- **Megvalósítás (G4–G5):** a kihúzás a CPU-n készül (double, a forgatásminimalizáló keretek
  sorrendfüggők), és procedurális mesh-ként kerül a poolba; a GPU-n a felület- és görbekiértékelés marad.
  A görbelekérdezések a `ParallelEach`-en belül is hívhatók (csak olvasnak). A kezdőprojekt `Rider`
  komponense a `vt::CurvePoint`-tal követi az `assets/curves/Path.vtcurve` görbét.
- Export: az `assets/` mappa már most bekerül a `game.pak`-ba, így a görbék és felületek külön munka
  nélkül exportálódnak. A lejátszó a `ProjectGeometry`-t a `ProjectAssets` mellett tölti be.

## 9. Ütemezés

| Fázis | Tartalom | Kész, ha |
|---|---|---|
| **G1 — Matematikai mag (CPU)** | `engine/geometry/curves/`: típusok, csomóvektorok, kiértékelés és deriváltak (Bézier, B-spline, NURBS, felületek), de Casteljau-vágás, fokszámemelés és -csökkentés, Boehm-beszúrás, interpoláció (görbe: A9.1; felület: Bézier és B-spline), ívhossz-tábla, legközelebbi pont; az asset-fájlok olvasása és írása | natív és webes unit tesztek: ismert értékek (a kör NURBS-szel pontosan kör), a referencia tesztrácsai, az interpoláció reziduuma, a vágás és a beszúrás alakmegőrzése, hibás fájlok elutasítása |
| **G2 — GPU-kiértékelés és megjelenítés** | WGSL-modulok, `GeometryEvaluator`, `AddProceduralMesh`, `ProjectGeometry`, `AssetKind::Curve`, `CurveRenderer` vonalpass; a felület `MeshRenderer`-rel rajzolódik | GPU-önteszt: a compute-eredmény visszaolvasva egyezik a CPU-referenciával; CI-képernyőkép a demó jelenetről (felület árnyékkal, görbe vonallal); a lejátszó egy exportált görbét és felületet mutat |
| **G3 — Szerkesztő** | létrehozás menüből, kontrollpontok overlay-je és mozgatása, Details panel, műveletek, visszavonás, hot reload | szerkesztőtesztek (parancsok, visszavonás, fájl oda-vissza), CI-képernyőkép kijelölt görbéről a kontrollpontokkal |
| **G4 — Procedurális használat** | `CurveSweep` (forgatásminimalizáló keretek, Wang és mtsai. 2008, „double reflection”), `PathFollower` ívhossz szerint | a cső vagy út zárt görbén is folytonos (nincs csavarodás az illesztésnél); a `PathFollower` állandó sebességet tart (a szomszédos képkockák lépéseinek eltérése < 1%) |
| **G5 — Játékkód** | ABI 4 görbe-host-függvények, SDK 0.3.0, a kezdőprojekt egy görbén mozgó kockával | az SDK smoke-teszt és a CI-játékexport a görbén mozgó entitást mutatja |

Becslés: G1 és G2 a nagyobb rész (a mag és a GPU-út), a G3 nagyjából akkora, mint a kettő együtt, a G4 és a
G5 kisebb. A fokszámcsökkentés a G1-ben készül (a többi Bézier-művelettel). Fázisonként egy commit-köteg, amely zöld CI-vel zárul. A fordítás helyben `-j1`, a
böngészős ellenőrzés a CI-ban fut (erőforrás-szabály).

## 10. Tesztelés

- **CPU (natív + webes `tests_core`):** analitikus értékek (egyenes, parabola, NURBS-kör sugara minden
  `t`-re), deriváltak véges differenciával, a bázisfüggvények összege mindenhol 1, vágás és beszúrás után a
  görbe pontjai változatlanok, interpolációs reziduum, a Geommod három tesztrácsa (túllövés mérése és
  a korlát), elfajuló esetek (összeeső pontok, nulla hosszú csomóintervallum, súly ≤ 0 elutasítása).
- **GPU (szerkesztő-önteszt a CI-ban):** néhány görbe és felület kiértékelése compute-ban, visszaolvasás,
  összevetés a CPU-referenciával.
- **Képernyőképek a CI-ban:** demó jelenet felülettel és vonallal; szerkesztő kijelölt görbével; exportált
  játék.
- **Fájlformátum:** oda-vissza írás és olvasás, ismeretlen mező tűrése, verziószám.

## 11. Kockázatok és nyitott kérdések

| # | Téma | Javaslat |
|---|---|---|
| K1 | A vertexbuffer `Storage` használata minden mesh-re érvényes, és ez néhány meghajtón lassíthat | mérés a G2-ben; ha kell, külön procedurális pool ugyanazzal a vertexformátummal |
| K2 | A felület rácsfelbontása messziről pazarló, közelről kevés (a CBT előtt) | asset-szintű `resolution` és kézi LOD; a valódi megoldás a CBT |
| K3 | A kontrollpontok kijelölése sok pontnál (például 64×64-es felület) zsúfolt | csak a kijelölt entitás pontjai látszanak; sor- és oszlopkijelölés; később doboz-kijelölés |
| K4 | A NURBS negatív vagy nulla súllyal elveszti a konvex burok tulajdonságot | a súly > 0 kötelező; az olvasó és a Details panel elutasítja |
| Q1 | Kell-e már a G2-ben a játékban látható vonal (`visibleInGame`)? | **eldöntve:** igen, a G2-ben |
| Q2 | A G5 (görbelekérdezés játékkódból, ABI 4) most kell, vagy az M8 idején? | **eldöntve:** most, a G5 nem opcionális |
| Q3 | Kell-e Bézier-fokszámcsökkentés? | **eldöntve:** igen, egyelőre egyszerű képlettel (Forrest: a két végről számolt inverz fokszámemelés, középen illesztve; pontos, ha a görbe korábban emelt volt), később pontosabb (legkisebb négyzetes) módszerre cserélhető |

## 12. Továbbfejlesztési lehetőségek

A v0.2.0 utáni megjegyzések (2026-12-29). Előbb a 0.2.n javítóverziók jönnek (a meglévő funkciók
átnézése és a hibák javítása), ezek a pontok utána, külön egyeztetés után következnek.

### 12.1 Paraméterezés görbéken — kész (0.2.n, 2026-12-30)

Korábban csak az interpoláló görbéknek volt paraméterezése (egyenletes, húrhossz, centripetális), és a
paramétertartományt a csomóvektor adta. Most:

- **Paraméterezési módok** (`Parametrization`, a beállításokkal együtt `ParameterSpacing`):
  - egyenletes;
  - húrhossz;
  - centripetális, állítható kitevővel (`exponent`, 0 és 1 között, alapértelmezés 0,5; a 0 az egyenletes,
    az 1 a húrhossz);
  - Foley–Nielson: a húrhossz, éles fordulóknál megnövelve. Az eredeti a Nielson-metrikát használja, mi
    euklideszi távolságot. A szakasz hossza
    `dᵢ · (1 + 3/2 · θ̂ᵢ · dᵢ₋₁/(dᵢ₋₁ + dᵢ) + 3/2 · θ̂ᵢ₊₁ · dᵢ₊₁/(dᵢ + dᵢ₊₁))`, ahol
    `θ̂ = min(π − θ, π/2)` és `θ` a pontnál bezárt belső szög. Nyitott görbe végpontjain `θ̂ = 0`.
  - ívhosszt közelítő (lásd lent);
  - kézi: szakaszonként egy pozitív, relatív érték (`intervals`). Kézire váltáskor a mostani paraméterekből
    indul, így az alak nem változik. Pontbeszúrás, -törlés, zárás és nyitás közben a lista követi a
    szakaszokat (a beszúrt pont felezi a szakaszát, törléskor a két szomszéd összeolvad).
- **Az ívhosszt közelítő paraméterezés** iteratív: húrhosszal indul, interpolál, megméri a görbe
  ívhosszát az adatpontok között, és ezek lesznek a következő csomóközök. Akkor áll meg, ha a paraméterek
  változása 10⁻⁹ alá csökken (legfeljebb 30 lépés).
  - Ez a fixpont-iteráció nem mindig konvergál. Cikcakkos adatnál egy hosszabb intervallum kidudorítja a
    szakaszát, ami tovább hosszabbítja. Ezért amint a változás nőni kezd, megáll, és a legutóbbi
    paraméterezést tartja meg.
  - Pontosan ívhossz szerint paraméterezett polinomiális vagy racionális görbe csak az egyenes, ezért ez
    mindig közelítés.
  - A pontos ívhossz szerinti mozgáshoz továbbra is az ívhossztábla való (`PathFollower`,
    `vt::CurvePoint`).
- **Ívhossz szerinti újraparaméterezés** (`ResampleByArcLength`, a szerkesztőben *Resample by arc
  length*): a görbe mentén egyenletes ívhosszon vett N pont egy új, húrhosszal interpolált B-spline
  adatpontjai lesznek, ugyanazzal a fokszámmal. Az alak kissé változik.
- **Csomók a kontrollpoligonból** (`KnotsFromControlPolygon`, *Knots from control polygon*), szabad
  kontrollpontú B-spline-ra. A választott módot (egyenletes, húrhossz, centripetális vagy Foley–Nielson) a
  kontrollpontokra alkalmazza. Nyitott görbénél átlagolt csomókat ad, zártnál egy periódus töréspontjait.
- **Paramétertartomány** (`CurveData::domain`, a fájlban `domain`): ha meg van adva, a csomóvektor affin
  leképezése `[a, b]`-re, az alak nem változik. Megadás nélkül a csomók saját tartománya érvényes, így a
  felezett görbék megtartják a maguk `[0, t]` és `[t, 1]` tartományát. Beállított tartománynál a felezés
  a két felet a megfelelő résztartományra képezi.
  - A lekérdezések és az SDK ívhosszt használnak, ezért a tartomány őket nem érinti.
  - A szerkesztő a tartományt és az adatpontok paramétereit ebben az egységben mutatja.
- **Szerkesztő** (Details panel): *Spacing* (mód, súgóval), *Exponent*, *Intervals* (kézi, húzható
  értékek), *Domain*, a *Parameters* lista, valamint a csomók és az újramintavételezés gombjai.

### 12.2 Paraméterezés felületeken — kész (0.2.n, 2026-12-30)

A 12.1 beállításai a felületeken irányonként (u és v) érvényesek.

- **Interpolált rácsnál** az egyes sorokból vagy oszlopokból számolt paramétereket átlagoljuk, minden
  módban. Az ívhossz-mód nagy rácson legfeljebb 16 egyenletesen választott vonalat mér, kevesebb (8)
  lépéssel, hogy a pontmozgatás interaktív maradjon.
- **Kézi csomóközök** irányonként adhatók meg; a kézi mód a mostani (átlagolt) paraméterekből indul.
- **Tartomány** irányonként (`domainU`, `domainV`).
- **A görbékből épített felületek** (a tervezett loft, kihúzás és Coons-folt) a forrásgörbék
  paraméterezését öröklik, vagy közös paraméterezést kapnak. Ez a felületépítő műveletekkel együtt készül
  el.

### 12.3 Kísérleti és alternatív reprezentációk (megbeszélendő)

- **T-spline:** helyi finomítás a tenzorszorzat teljes sorai nélkül, vízzáró illesztés.
- **Newton-forma:** osztott differenciák; olcsó pontbeszúrás interpolációnál.
- **PH-görbék** (pitagoraszi hodográf): polinomiális ívhossz és racionális offset. Közvetlenül segít a
  12.1 ívhossz-kérdésén.
- **Klotoid** (Euler-spirál): lineárisan változó görbület; utak és sínek átmenetíveihez.
- **Hierarchikus és helyileg finomítható splineok:** THB-, LR- és PHT-splineok.
- **Subdivision felületek:** Catmull–Clark és Loop; tetszőleges topológia, a NURBS-sel rokon határeset.
- **Háromszög alapú Bézier-foltok és Gregory-foltok:** nem négyszög alapú kitöltéshez.
- **Coons- és Gordon-felületek:** felület határgörbékből vagy görbehálóból.
- **Blossoming (polárforma):** a csomó- és fokszámműveletek egységes leírása.
- **Implicit és SDF-felületek:** a parametrikus felületek mellett.

### 12.4 A SolidMesh zárt felületre vonatkozó megszorítása

A SolidMesh-terv zárt (vízzáró) felületet tételez fel. Ez nem végleges korlát: a felhasználó egy korábbi
dolgozatában foglalkozott a megkerülésével. A SolidMesh-terv előtt külön megbeszéljük.

