# Központi bejelentkezés: átállási terv

> Állapot: **megvalósítva (1–5. lépés)**, a kiadás és a szerverfrissítés (6.) hátravan (2027-01-02). Ami a kódban a
> tervtől eltér, az itt már javítva van.
> Alap: Installer 1.3.0 és `auth` modul 1.3.0 (`docs/release-contract.md`, `modules/auth/docs/client-contract.md`,
> `modules/auth/docs/theming.md`, valamint a modul forrása). A kért bővítések elkészültek, a
> forrásban ellenőrizve: [Installer_FeatureRequest.md](../Installer_FeatureRequest.md); csak az önálló regisztráció
> (A8) marad későbbre.

## 1. Cél

A Verteron nem tárol jelszót és nem léptet be senkit: ezt az Installer `auth` modulja végzi (e-mail, jelszó,
hitelesítő alkalmazás kódja). A Verteronnál marad a saját munkamenet, a projektek tulajdonosa és a tárhelykvóta.

| | Ma | Utána |
|---|---|---|
| Jelszó, belépés | `user_identities.secret_hash`, `/login` | az auth szolgáltatás |
| Regisztráció | `/register`, `VERTERON_REGISTRATION` | nincs; csak meghívóval (2.1) |
| Ki használhatja | bárki, aki regisztrál | csak akinek az üzemeltető hozzáférést adott a Verteronhoz (`access: "listed"`) |
| Jelszócsere, eszközök | `/account` | az auth szolgáltatás `/profile` oldala, az `/account`-ról linkelve |
| Munkamenet | `vt_session`, 30 nap | `vt_session`, percenként ellenőrizve a szolgáltatásnál |
| Kijelentkezés | csak a Verteronból | az eszközről, minden alkalmazásból (az auth modul alapértelmezett módja) |
| Kétlépcsős belépés | nincs | mindenkinek kötelező |

## 2. Folyamat

```mermaid
sequenceDiagram
    participant B as Böngésző
    participant V as Verteron
    participant A as Auth szolgáltatás
    B->>V: GET /login?next=/projects
    V-->>B: 303 /authorize (state, PKCE), rövid életű aláírt süti
    B->>A: belépés (első alkalommal az összekapcsolás elfogadása)
    A-->>B: 303 /auth/callback?code&state
    B->>V: GET /auth/callback
    V->>A: POST /api/v1/token (Basic, code_verifier)
    A-->>V: sid, user (id, email, name, emailVerified), checkAfter
    V-->>B: vt_session, 303 next
    loop kéréskor, legfeljebb checkAfter másodpercenként
        V->>A: POST /api/v1/session/check
        A-->>V: active, vagy a vége oka
    end
```

- **`GET /login`**: nincs saját űrlap; érvényes munkamenettel a `next` címre, különben azonnal a szolgáltatáshoz küld. A `state`, a `code_verifier` és a `next` egy 10 percig
  élő, HMAC-cel aláírt, `HttpOnly`, `SameSite=Lax` sütibe kerül; a süti neve a `state`-ből származik, így két lap
  egyszerre is beléphet.
- **`GET /auth/callback`**: `state`-ellenőrzés, kódcsere, a felhasználó megkeresése vagy létrehozása, új munkamenet.
  `error=access_denied` esetén (a belépő a *Cancel* gombot nyomta, vagy nincs hozzáférése) külön oldal: a Verteronhoz
  meghívó kell; *Try again* és *Back to the home page* gombbal. Fiókot váltani a szolgáltatás oldalán lehet.
  Más hibánál hibaoldal *Try again* gombbal; automatikus újrapróbálás nincs (nem alakulhat ki átirányítási kör).
- **`POST /logout`**: törli a saját munkamenetet, majd az auth szolgáltatás `/logout` címére küld (`state`-tel).
- **`/register`**: átirányít a `/login`-ra, a régi linkek miatt. A *Create account* gombok eltűnnek; a kezdőlap és az
  útmutató kiírja, hogy a Verteron egyelőre csak meghívóval használható.

### 2.1. Meghívás

Egy központi fiók önmagában nem elég, a Verteronhoz külön meghívó kell. Új és meglévő felhasználónál ugyanaz történik:

```mermaid
flowchart TD
    M["installer auth invite add verteron --email ..."] --> L[Link, amit az üzemeltető elküld]
    L --> Q{Van központi fiókja a címnek?}
    Q -- nincs --> N[Név, jelszó, hitelesítő alkalmazás, helyreállító kódok]
    Q -- van --> S[Belépés, ha még nem lépett be, majd Accept the invitation]
    N --> G[Hozzáférés és összekapcsolás egyszerre]
    S --> G
    G --> V["Verteron /login, onnan belépve a /projects"]
```

| Művelet | Parancs |
|---|---|
| Meghívó | `installer auth invite add verteron --email … [--name …]`, vagy a menüben *Invite someone to an application* |
| Meghívók listája | `installer auth invite list verteron` |
| Új link a még érvényes helyett | `installer auth invite renew verteron --email …`; lejárt meghívónál újra `invite add` kell |
| El nem fogadott meghívó visszavonása | `installer auth invite revoke verteron --email …` |
| Elfogadott hozzáférés visszavonása | `installer auth access revoke verteron <e-mail>`; a Verteron legfeljebb egy percen belül kilépteti, a projektjei megmaradnak |

- A link megnyitása nem változtat semmit; fiók és hozzáférés az elfogadáskor keletkezik. Csak a meghívott cím fiókja
  fogadhatja el, más fiókkal *Use another account* jelenik meg.
- Az auth szolgáltatás adminisztrátora sem kivétel, neki is kell hozzáférés.
- A meghívó végén a szolgáltatás a `branding.homepage` címre küld, ez a `/login`: onnan a szokásos folyamat kérdés
  nélkül beléptet.
- Az `access: "all"` beállítású alkalmazások nyíltak, ezeket a Verteronhoz meghívott személy is használhatja.

## 3. Szerveroldali felépítés

| Fájl | Változás |
|---|---|
| `src/auth/signInService.ts` | új: `exchange` (token), `check`, `accountStatus` (users/check); 3 s időkorlát; külön hibatípus a „nem elérhető” és az „elutasítva” esetre |
| `src/auth/signInFlow.ts` | új: PKCE, `state`, aláírt süti, az `/authorize` és `/logout` cím |
| `src/auth/sessionService.ts` | `auth_sid`, `checked_at`, ellenőrzés, türelmi idő; a CSRF-token marad |
| `src/auth/accountService.ts` | új: a központi fiók és a Verteron-felhasználó összerendelése, régi fiók átvétele |
| `src/auth/authProvider.ts`, `passwordProvider.ts` | megszűnik; a `passwordHash.ts` csak az átvételhez marad, később törölhető |
| `src/admin.ts` | új: az üzemeltető parancsai (5., 5.1.) |
| `src/routes/pages.ts`, `views/` | új útvonalak; `login.ejs`, `register.ejs` megszűnik; `account.ejs`: név, e-mail, tárhely, *Manage sign-in* (`/profile?client_id=…`, onnan van visszaút), régi fiók átvétele |
| `src/http/security.ts` | a `form-action` irányelvbe az auth cím is bekerül: enélkül a Chrome a `POST /logout` utáni átirányítást letiltja |
| `src/http/app.ts` | statikus fájlokhoz nem kell munkamenetet feloldani (ma minden `/static/` kérés ezt teszi) |
| `src/config.ts` | `AUTH_PUBLIC_URL`, `AUTH_API_URL`, `AUTH_CLIENT_ID`, `AUTH_CLIENT_SECRET`, `AUTH_REDIRECT_URI`; `VERTERON_REGISTRATION` megszűnik |

**Ellenőrzés.** Ha az utolsó ellenőrzés régebbi a `checkAfter` értéknél, a kérés előbb rákérdez; egy munkamenethez
egyszerre csak egy kérdés fut. `active: false` esetén a munkamenet törlődik: oldalon `/login`, az API-n 401. A név
és az e-mail minden ellenőrzéskor frissül.

**Ha a szolgáltatás nem elérhető** (időtúllépés, 5xx, újraindítás): az utolsó sikeres ellenőrzés még 10 percig
érvényes, így egy auth-frissítés nem szakít meg mentést. Utána a védett oldalak és az API 503-at adnak, de a
munkamenet megmarad. A türelmi idő ára: egy visszavont hozzáférés kiesés alatt legfeljebb ennyivel később szűnik meg.

**Hibás kliens-titok** (401): öt hiba 15 percre zárolja a klienst, ezért 401 után az egész folyamat egy percig nem
kérdez újra, és a napló kiírja az okot.

**`/healthz`** nem függ az auth szolgáltatástól (csak jelzi: `auth: true|false`). Az `AUTH_*` változók nélkül a
szerver elindul, a nyilvános oldalak működnek, a belépés 503: a kiadás önellenőrzése így indítja a képet.

**Sütik.** A `vt_session` `Strict` helyett `Lax` lesz: más tartományon futó auth szolgáltatásnál a visszatérés utáni
első kérés `Strict` sütit nem biztos, hogy visz. A módosító kéréseket továbbra is az Origin-ellenőrzés és a
CSRF-token védi.

## 4. Adatbázis: `0002_central_auth.sql`

- `user_identities`: új sorok `provider = 'installer'`, `subject` = a központi fiók `id`-ja, titok nélkül. A tábla
  ezt már ma is tudja.
- `users`: új `name` oszlop. Az `email` egyedi indexe megszűnik: az e-mail csak megjelenített adat, a régi és az új
  fiók átmenetileg egyezhet.
- `sessions`: új `auth_sid`, `checked_at`, `check_after`. A régi munkamenetek törlődnek, mindenki újra belép.
- A `sid` a kliens-titok nélkül használhatatlan, ezért olvashatóan tárolható; a böngészőhöz és a naplóba nem kerül.

A migráció csak bővít, az új oszlopoknak van alapértéke. Visszaállni régebbi kiadásra a frissítés előtti mentésből
biztonságos; az azóta készült mentések ekkor elvesznek.

## 5. Meglévő fiókok átvétele

Az e-mail-egyezés önmagában nem bizonyíték: a felhasználó megerősítés nélkül átírhatja a címét. Az `emailVerified`
viszont megkülönbözteti az üzemeltető által megadott (`true`) és a felhasználó által átírt (`false`) címet.

1. Az első központi belépés új, üres Verteron-felhasználót hoz létre. Automatikus összerendelés nincs.
2. Az `/account` (és üres listánál a `/projects`) felajánlja az átvételt:
   - ha `emailVerified: true`, és ugyanezzel a címmel van régi fiók: *Move projects from your old account*, **jelszó
     nélkül**, a projektek számával, egy gombbal;
   - minden más esetben a régi e-mail és a **régi jelszó** kell, a mai belépésével azonos korlátozással.
3. Egy tranzakcióban a projektek az új felhasználóhoz kerülnek, a nagyobb kvóta marad, a régi felhasználó törlődik.
   A mentések és fájlok a projekthez tartoznak, nem mozognak.
4. Ha a cím is más és a jelszó is elveszett, az üzemeltető parancsa: `node dist/src/admin.js claim <régi e-mail>
   <központi azonosító>`.

Az `auth` 1.3.0 előtt létrehozott központi fiókok címe mindig `verified`, akkor is, ha a felhasználó átírta. Ezért a
Verteron frissítése előtt az `installer auth user list` kimenetében ellenőrizni kell a meglévő fiókok címét.

Ha minden fiók átkerült, egy későbbi kiadás (`0003`) törli a jelszó-hasheket és a maradék jelszókódot.

### 5.1. Törölt központi fiókok

`node dist/src/admin.js accounts` a `POST /api/v1/users/check` hívással (százasával) kiírja, melyik Verteron-felhasználó
központi fiókja `deleted`, `disabled` vagy `unlinked`, hány projekttel és mekkora tárhellyel. Törölni csak a `deleted`
állapotúakat lehet, külön paranccsal (`accounts remove <azonosító> --confirm <azonosító>`). Automatikus törlés nincs:
egy tévesen törölt fiók projektjei nem állíthatók vissza.

## 6. Kiadás és telepítés (`deploy/`, a motor sessionjével egyeztetve)

- `deploy.json`: `schemaVersion: 3`, `database` → `modules.database`, és:

  ```json
  "auth": {
    "required": true,
    "minVersion": "1.3.0",
    "description": "Verteron Engine",
    "callbackPath": "/auth/callback",
    "logoutPath": "/",
    "access": "listed",
    "branding": {
      "theme": "auth-theme.tar.gz", "logo": "logo.svg", "base": "none",
      "homepage": "/login",
      "tagline": { "en": "Web game engine", "hu": "Webes játékmotor" }
    }
  }
  ```
- `docker-compose.deploy.yml`: az `app` csatlakozik az `auth` hálózathoz (`${AUTH_NETWORK}`, `external`).
- **A fordító nem kaphatja meg a titkokat.** A `compiler` ugyanazt a `.env.production`-t olvassa, és felhasználói
  kódot fordít. A compose-ban `AUTH_CLIENT_SECRET: ""` és `DATABASE_URL: ""` írja felül őket, a
  `compiler/main.ts` szűrője pedig az `AUTH_` nevekre is kiterjed.
- `release.yml`: `auth-theme.tar.gz` csomagolása, a `SHA256SUMS`-ba és a kiadásba.
- A `minVersion` kulcsot az Installer 1.3.0 ismeri; régebbi a kiadást „unknown field” hibával utasítja el. A kiadási
  jegyzetbe: Installer 1.3.0 és `auth` 1.3.0 szükséges.
- Frissítés a szerveren: az Installer és az `auth` már 1.3.0 (2027-01-02), ezekkel nincs teendő. Mentés → a meglévő
  központi fiókok címének ellenőrzése (5.) → Verteron frissítése `--auth-public-url https://<subdomain>` → az
  üzemeltető meghívja saját magát, majd a többieket (2.1) → régi fiókok átvétele. Meghívni csak a Verteron frissítése
  után lehet, mert az hozza létre a klienst; addig senki nem tud belépni.

## 7. A belépőoldalak kinézete

`server/auth-theme/`: `style.css`, `logo.svg`, `fonts/` (Verteron Display a címekhez, Inter a
szöveghez). A VisualDesign.md színei, ferdén vágott panelek, villám elválasztó, CSS-ből rajzolt csillagháttér.
Szkript nem adható hozzá, ezért a WebGL-háttér ott nem fut. A logó az **animált logó felépülés nélkül**
(`verteron-logo-dark-loop.svg`, 33 KB), hogy az űrlap ne tűnjön betöltőképernyőnek: a szolgáltatás 1.3.0 óta engedi az SVG saját stílusát, és a fájl átmegy az
ellenőrzésén. Az új oldalak is a mi kinézetünket viselik, ezeket is meg kell rajzolni: `invite` (két változat) és
`no-access`.

## 8. Fejlesztés és tesztek

- `server/test/devAuth.ts`: kis helyettesítő szolgáltatás ugyanazzal a HTTP-felülettel (`/authorize`,
  `/logout`, `token`, `check`, `users/check`, `access_denied`). Ezt használja a helyi futtatás, a tesztek `Client.register`-e és a CI
  `e2e-session.mjs`-e. Csak külön indítható, a kiadott képbe nem kerül, így az éles kódban nincs kiskapu.
- Tesztek: hozzáférés nélküli fiók, visszavonás nyitott munkamenet alatt (`access_revoked`), `error=access_denied`;
  hibás vagy újrahasznált `state` és `code`; minden `reason`; kiesés a türelmi időn belül és túl; 401 utáni
  szünet; `next` más oldalra; fiókátvétel jó és rossz jelszóval, jelszó nélkül `emailVerified`
  `true` és `false` esetén; törölt fiókok listája; CSP a kijelentkezésnél;
  `BASE_PATH`; migráció meglévő adatokon.
- Egy kézi próba a valódi `auth` 1.3.0 képpel, meghívóval új és meglévő fiókra is, hogy a helyettesítő és az igazi ne térjen el.

## 9. A szerkesztőt érintő hiba

Ha munka közben lejár a munkamenet, a szerkesztő azt írja: lépj be egy másik lapon, majd próbáld újra. Az új
munkamenettel azonban a **CSRF-token is új**, a szerkesztő a régit küldi, ezért az újrapróbálás 403-at kap, és az
oldal újratöltésével a nem mentett munka elveszik. A központi kijelentkezés miatt ez gyakoribb lesz.

Javítás: a `/api/me` adja vissza a tokent; a `client/editor/api.ts` 403 `csrf` esetén lekéri, és ha a felhasználó
ugyanaz, egyszer újrapróbálja. A kliensoldali rész a motor sessionjéé.

## 10. Lépések

| # | Tartalom | Kié |
|---|---|---|
| 1 | kliens, belépési folyamat, munkamenet, migráció, `dev-auth`, tesztek | web |
| 2 | oldalak: fejléc, `/account`, fiókátvétel, hibaoldalak; útmutató, README, Architecture 13.2–13.5 | web |
| 3 | `auth-theme`; a kinézet a modul valódi oldalaival és CSP-jével ellenőrizve | web |
| 4 | szerkesztő: token frissítése | motor (kis változás) |
| 5 | `deploy.json`, compose, `release.yml`, CI | motor, a webes session előkészíti |
| 6 | kézi próba a valódi szolgáltatással, kiadás, szerverfrissítés, meghívók | motor + felhasználó |
| 7 | későbbi kiadás: a jelszókód és a régi adatok törlése | web |

Az 1–5. lépés egy pull request, mert részben kiadva a belépés nem működne.

## 11. Döntések (felhasználó, 2027-01-02)

| # | Kérdés | Döntés |
|---|---|---|
| D1 | Ki kaphat fiókot? | Csak meghívott. A Verteron még nem nyílt szolgáltatás; az önálló regisztráció (A8) későbbi lehetőség. |
| D2 | Mit tegyen a *Sign out*? | Az auth modul alapértelmezett módja: az adott eszközön a központi fiókból léptet ki, nem csak a Verteronból. |
| D3 | Ki használhatja a Verteront? | Nem minden központi fiók: a Verteronhoz külön meghívó kell (`access: "listed"`). |
