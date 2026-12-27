# Fejlesztési kérés az Installerhez — több szolgáltatásból álló alkalmazások

> Kérelmező projekt: **Verteron** (webes játékmotor és szerkesztő)
> Érintett repó: `bbalazs2002/Installer` (vizsgált állapot: `main`, 2026-12-27)
> Dátum: 2026-12-27

## Állapot: Installer 0.4.0 (ellenőrizve 2026-12-27)

| Kérés | Állapot | Megjegyzés |
|---|---|---|
| FR-1 több image | ✅ kész | `schemaVersion: 2`, `images[]` (legfeljebb 8); a helyigény az összes image méretéből számolódik; a rotáció az image-eket is törli; a kötetmentés a kötetet csatoló szolgáltatás image-ével fut. Az opcionális digest-alapú letöltés-kihagyás nincs benne (a Verteron tervében fejlesztési lehetőségként szerepel). |
| FR-2 szolgáltatásonkénti egészség | ✅ kész | `services.<name>.health`: `docker` vagy `none`; a fő szolgáltatás továbbra is HTTP-n. |
| FR-3 szolgáltatásvezérlés | ✅ kész | `installer service <app> <service> stop\|start\|restart\|status`, *Services* menü CPU- és memóriaadatokkal; egy leállított opcionális szolgáltatás frissítés után is leállítva marad. |
| FR-4 szigorító beállítások | ✅ kész, eltéréssel | A `security_opt: [no-new-privileges:true]` csak **pontosan ebben az egysoros formában** mentes. Az erőforráskorlátok `!` jelzést kapnak (megjelennek, de nem kérdeznek és nem állítják meg a felügyelet nélküli frissítést). A `cap_drop`, `read_only` és `tmpfs` nem jelölt. |
| FR-5 dokumentáció | 🟡 részben | A több szolgáltatásról, a `db` hálózatról és a jelölési szintekről szóló rész megvan. A belső (`internal: true`) hálózat nincs megemlítve; technikailag működik. |
| FR-6 további assetek | ⛔ visszavonva | Az SDK saját `sdk-vX.Y.Z` release-sorozatban jelenik meg; az Installer a nem SemVer tageket figyelmen kívül hagyja (`github_http.py`, `flows_install.py`). |
| Bónusz | ✅ | Egyetlen image sem töltődik le registryből (`--pull never`); minden futtatott image-nek a release-ben kell lennie. |

**Tesztek:** 764 tesztből 763 sikeres. Az egy hiba (`tests.test_cli.PlanTests.test_plan_prints_and_changes_nothing`)
**környezeti**: a teszt a valódi 2570-es portot ellenőrzi, amit ezen a szerveren az `investment` konténer
használ („Port 2570 is in use”). Javaslat: a teszt használjon szabad portot, vagy mockolja a portellenőrzést.

---

## Háttér

A Verteron két, folyamatosan futó szolgáltatásból áll:

| Szolgáltatás | Feladat | Image |
|---|---|---|
| `app` | statikus kliens (WASM, JS) kiszolgálása, perzisztencia-API (REST), `/healthz` | kicsi (~100 MB) |
| `compiler` | a felhasználók C++ játékkódjának fordítása WASM-ra, feladatsorból (Postgres) dolgozik | nagy (~1–2 GB: emsdk, clang, motor SDK-k) |

A `compiler` nem megbízható kódot fordít, ezért elkülönítve, szigorított beállításokkal fut:
nincs adatbázis-hálózata, csak egy belső hálózaton éri el az `app`-ot, csak olvasható
fájlrendszer, korlátozott memória, CPU és folyamatszám.

## A jelenlegi állapot vizsgálata

| Terület | Állapot | Hivatkozás |
|---|---|---|
| Több szolgáltatás egy compose fájlban | ✅ működik: a `compose up` mindet indítja, a kötetellenőrzés minden szolgáltatást bejár | `volumes.py: parse_compose_config` |
| `tmpfs` kötetek | ✅ engedélyezett (nem tárol perzisztens adatot) | `volumes.py: check_volumes` |
| Saját (nem `external`) hálózat, pl. `internal: true` | ✅ technikailag működik, de a szerződés nem említi | `docs/release-contract.md` |
| **Több image egy release-ben** | ❌ egyetlen `image.tar.gz` és egyetlen `image.name` | `installer.py: IMAGE_ASSET`, `manifest.py: image_name` |
| **Szolgáltatásonkénti egészség-ellenőrzés** | ❌ csak az `app` HTTP `/healthz` végpontja | `health.py` |
| **Egy szolgáltatás leállítása és újraindítása** | ❌ csak az egész projekt állítható le (`compose_stop`) | `docker_cli.py` |
| Biztonsági szigorítás a compose-ban | ⚠️ a `security_opt` kockázatosként jelölt, akkor is, ha szigorít | `composediff.py: RISKY_KEYWORDS` |

Kerülőút a több image hiányára: egyetlen image, amiben minden benne van, két szolgáltatással
(eltérő `command:`). Ez működik, de az `app` image-et 1–2 GB-ra duzzasztja, és a
fordítóeszközök a webes szolgáltatás konténerében is jelen lennének, ami nagyobb támadási
felületet jelent. Ezért nem javasolt.

---

## Kérések

### FR-1 — Több image egy release-ben (szükséges)

`deploy.json` bővítése (visszafelé kompatibilisen: ha nincs `images`, a régi `image` mező
érvényes):

```json
{
  "schemaVersion": 1,
  "image":  { "name": "verteron" },
  "images": [
    { "name": "verteron",          "asset": "image.tar.gz" },
    { "name": "verteron-compiler", "asset": "image-compiler.tar.gz" }
  ]
}
```

- Minden `asset` szerepel a `SHA256SUMS`-ban; a letöltés és az ellenőrzés image-enként történik.
- Mindegyik címkéje a verzió `v` nélkül (`verteron-compiler:1.2.0`); a compose
  `${APP_VERSION}`-nel hivatkozik rájuk.
- A helyigény becslése (`needed = size * 3 + GIB`) az összes image méretének összegével számol.
- A régi release-ek törlésekor (`keep`) az összes hozzájuk tartozó image törlődik.
- A kötetmentő segédkonténer az első image-et (`images[0]`) használja.
- **Optimalizáció (opcionális):** ha egy image tartalma (digest) nem változott az előző release
  óta, ne kelljen újra letölteni. A `deploy.json` az image-ekhez `digest` mezőt is tartalmazhat,
  és ha a helyi image digestje megegyezik vele, a letöltés kimarad. A fordító image ritkán
  változik, de nagy.

### FR-2 — Szolgáltatásonkénti egészség-ellenőrzés (szükséges)

```json
"services": {
  "app":      { "health": "http" },
  "compiler": { "health": "docker", "timeoutSeconds": 180 }
}
```

- `http`: a mostani működés (`health.path`, verziómező).
- `docker`: a compose fájlban megadott `healthcheck` állapota
  (`docker inspect --format '{{.State.Health.Status}}'` → `healthy`).
- `none`: csak az számít, hogy a konténer fut.
- A telepítés akkor sikeres, ha minden nem opcionális szolgáltatás egészséges (lásd FR-3).
  Ha nincs `services` mező, a mostani működés marad.

### FR-3 — Szolgáltatás felfüggesztése és újraindítása (szükséges)

A `compiler` szolgáltatás karbantartás vagy terhelés miatt külön is leállítható legyen,
az `app` futása mellett.

- Menü: *Status → szolgáltatások listája* (állapot, egészség, CPU/memória a `docker stats`-ból),
  szolgáltatásonként *Stop / Start / Restart*.
- Parancssor: `installer service <app> <service> stop|start|restart|status`
  (ugyanazzal a kilépési kód-logikával, mint a többi parancs).
- `deploy.json`: `"services": { "compiler": { "optional": true } }`. Egy opcionális
  szolgáltatás hibája nem buktatja el a telepítést, csak figyelmeztetést ad. Egy leállított
  opcionális szolgáltatás frissítés után is leállítva marad, ha a felhasználó így döntött
  (az állapotot a `state` tárolja).

### FR-4 — Szigorító beállítások a compose felülvizsgálatban (javasolt)

A szigorító beállítások ne számítsanak kockázatosnak (a `user: ${APP_UID}:${APP_GID}` mintájára):

| Beállítás | Javasolt kezelés |
|---|---|
| `security_opt: [no-new-privileges:true]` | nem jelölt (csak pontosan ez az érték) |
| `cap_drop: [ALL]` | nem jelölt (nincs is a listán, de a szerződésben érdemes említeni) |
| `read_only: true` | nem jelölt |
| `mem_limit`, `cpus`, `pids_limit` | nem jelölt |
| `networks: { sandbox: { internal: true } }` | a szerződés említse engedélyezettként |

### FR-5 — A szerződés dokumentációja (szükséges)

A `docs/release-contract.md` bővítése:
- példa több szolgáltatásos compose-ra (két image, belső hálózat, szigorított fordító-szolgáltatás);
- az `images[]` és `services` mezők leírása;
- annak rögzítése, hogy csak az adatbázist használó szolgáltatás csatlakozzon a `db` hálózathoz.

### FR-6 — További release-assetek engedélyezése (visszavonva)

A Verteron ugyanabban a GitHub release-ben a motor SDK-ját is kiadja
(`verteron-sdk-X.Y.Z.tar.gz`), hogy a motor az online szerkesztő nélkül is használható legyen.

- A kód már most is csak a hiányzó kötelező asseteket ellenőrzi (`installer.py: missing_assets`),
  a többit figyelmen kívül hagyja.
- A `docs/release-contract.md` viszont azt írja, hogy egy release „pontosan ezeket” az asseteket
  tartalmazza. Kérés: a szerződés mondja ki, hogy **további assetek megengedettek, és az Installer
  figyelmen kívül hagyja őket** (a `SHA256SUMS` tartalmazhatja ezeket is). Egy teszt rögzítse ezt
  a viselkedést.

---

## Példa: a Verteron tervezett `docker-compose.deploy.yml` fájlja

```yaml
services:
  app:
    image: verteron:${APP_VERSION}
    env_file: .env.production
    ports:
      - "127.0.0.1:${PORT}:${PORT}"
    networks: [db, sandbox]
    restart: unless-stopped

  compiler:
    image: verteron-compiler:${APP_VERSION}
    networks: [sandbox]                    # nincs db, nincs internet
    read_only: true
    tmpfs:
      - /tmp:size=2g
    volumes:
      - compile_cache:/cache               # deploy.json: backup: false
    cap_drop: [ALL]
    security_opt: [no-new-privileges:true]
    mem_limit: 4g
    cpus: 2
    pids_limit: 256
    healthcheck:
      test: ["CMD", "/opt/compiler/healthcheck"]
      interval: 30s
    restart: unless-stopped

networks:
  db:
    external: true
    name: "${DB_NETWORK}"
  sandbox:
    internal: true

volumes:
  compile_cache:
```

## Elfogadási feltételek

1. Egy `images` nélküli `deploy.json`-nal (Investment, Games Center) a működés változatlan.
2. A fenti compose és egy két image-es release telepíthető, frissíthető és visszaállítható;
   a régi release-ek image-ei törlődnek.
3. A `compiler` egészségtelen állapota (`optional: false` esetén) elbuktatja a telepítést,
   és a helyreállító menü megjelenik.
4. A `service … stop` után a `compiler` leállítva marad, és az `app` tovább fut.
5. Az FR-4 beállításai nem jelennek meg `!!` jelöléssel a compose diffben.
6. Egy release a kötelezőkön felül további asseteket is tartalmazhat (pl. `verteron-sdk-1.2.0.tar.gz`),
   és ez nem akadályozza a telepítést.
