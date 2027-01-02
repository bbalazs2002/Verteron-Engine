# Központi bejelentkezés: átállási terv

> Állapot: **terv, a döntések megvannak (11. fejezet), a megvalósítás indítására vár** (2027-01-02). Kód még nem
> változott.
> Alap: Installer 1.2.1 és `auth` modul 1.2.1 (`docs/release-contract.md`, `modules/auth/docs/client-contract.md`,
> `modules/auth/docs/theming.md`, valamint a modul forrása). Ami a modulból hiányzik:
> [Installer_FeatureRequest.md](../Installer_FeatureRequest.md) (A1–A8).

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
    A-->>V: sid, user (id, email, name), checkAfter
    V-->>B: vt_session, 303 next
    loop kéréskor, legfeljebb checkAfter másodpercenként
        V->>A: POST /api/v1/session/check
        A-->>V: active, vagy a vége oka
    end
```

- **`GET /login`**: nincs saját űrlap, azonnal továbbküld. A `state`, a `code_verifier` és a `next` egy 10 percig
  élő, HMAC-cel aláírt, `HttpOnly`, `SameSite=Lax` sütibe kerül; a süti neve a `state`-ből származik, így két lap
  egyszerre is beléphet.
- **`GET /auth/callback`**: `state`-ellenőrzés, kódcsere, a felhasználó megkeresése vagy létrehozása, új munkamenet.
  `error=access_denied` esetén (A3) külön oldal: a Verteronhoz meghívó kell.
  Más hibánál hibaoldal *Try again* gombbal; automatikus újrapróbálás nincs (nem alakulhat ki átirányítási kör).
- **`POST /logout`**: törli a saját munkamenetet, majd az auth szolgáltatás `/logout` címére küld (`state`-tel).
- **`/register`**: átirányít a `/login`-ra, a régi linkek miatt. A *Create account* gombok eltűnnek; a kezdőlap és az
  útmutató kiírja, hogy a Verteron egyelőre csak meghívóval használható.

### 2.1. Meghívás

Egy központi fiók önmagában nem elég: a Verteronhoz külön hozzáférés kell. A modul 1.2.1-es változatával:

| Kit hívunk meg | Parancsok |
|---|---|
| Új személy | `installer auth user add --email … --name … --app verteron`, majd `installer auth access grant verteron <e-mail>`; a kiírt linket az üzemeltető küldi el |
| Meglévő központi fiók | `installer auth access grant verteron <e-mail>`; meghívólink nincs, a Verteron címét kell elküldeni |
| Visszavonás | `installer auth access revoke verteron <e-mail>`; a Verteron a következő ellenőrzéskor (legfeljebb egy perc) kilépteti, a projektjei megmaradnak |

- Az `--app` csak a regisztrációs oldal kinézetét adja, **hozzáférést nem**. Ha a második parancs kimarad, a
  meghívott elkészíti a fiókját, majd „No access” oldalt kap. Az A1 ezt megszünteti.
- Az auth szolgáltatás adminisztrátora sem kivétel, neki is kell hozzáférés.
- Az `access: "all"` beállítású alkalmazások nyíltak, ezeket a Verteronhoz meghívott személy is használhatja a központi
  fiókjával; külön korlátozás nem kell.

**Cél az A1 után:** új és meglévő felhasználónál ugyanaz a parancs (`installer auth invite add verteron --email …`),
ugyanaz a link és ugyanaz a „You are invited to Verteron Engine” oldal. Az új személy ott fiókot készít, a meglévő
belép, majd mindkettő elfogadja a meghívót, és a Verteronban köt ki. A Verteron kódját ez nem érinti: a meghívó végén
a szolgáltatás a `/login` címre küld, onnan a szokásos folyamat indul.

## 3. Szerveroldali felépítés

| Fájl | Változás |
|---|---|
| `src/auth/authServiceClient.ts` | új: `token`, `check`, `end`; 3 s időkorlát; külön hibatípus a „nem elérhető” és az „elutasítva” esetre |
| `src/auth/signInFlow.ts` | új: PKCE, `state`, aláírt süti, az `/authorize` és `/logout` cím |
| `src/auth/sessionService.ts` | `auth_sid`, `checked_at`, ellenőrzés, türelmi idő; a CSRF-token marad |
| `src/auth/accountLink.ts` | új: a központi fiók és a Verteron-felhasználó összerendelése, régi fiók átvétele |
| `src/auth/authProvider.ts`, `passwordProvider.ts`, `passwordHash.ts` | a jelszó-ellenőrzés csak az átvételhez marad, a 2. kiadásban törölhető |
| `src/routes/pages.ts`, `views/` | új útvonalak; `login.ejs`, `register.ejs` megszűnik; `account.ejs`: név, e-mail, tárhely, *Manage sign-in*, régi fiók átvétele |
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

A migráció csak bővít. Visszaállás régebbi kiadásra a frissítés előtti mentésből lehetséges; az azóta készült
mentések ekkor elvesznek.

## 5. Meglévő fiókok átvétele

**E-mail-egyezés alapján automatikusan összerendelni nem szabad.** Az auth szolgáltatásban a felhasználó
megerősítés nélkül átírhatja az e-mail-címét (A2). Aki beírja egy régi Verteron-fiók címét, megkapná a projektjeit.

Helyette:

1. Az első központi belépés új, üres Verteron-felhasználót hoz létre.
2. Amíg vannak át nem vett régi fiókok, az `/account` (és üres listánál a `/projects`) felajánlja:
   *Move projects from an old account*. Ehhez a régi e-mail és a **régi jelszó** kell, a belépésével azonos
   korlátozással.
3. Egy tranzakcióban a projektek az új felhasználóhoz kerülnek, a nagyobb kvóta marad, a régi felhasználó törlődik.
   A mentések és fájlok a projekthez tartoznak, nem mozognak.
4. Elfelejtett régi jelszóhoz az üzemeltető parancsa: `node dist/src/admin.js claim <régi e-mail> <központi azonosító>`.

Ha minden fiók átkerült, egy későbbi kiadás (`0003`) törli a jelszó-hasheket és a maradék jelszókódot.

## 6. Kiadás és telepítés (`deploy/`, a motor sessionjével egyeztetve)

- `deploy.json`: `schemaVersion: 3`, `database` → `modules.database`, és:

  ```json
  "auth": {
    "required": true,
    "description": "Verteron Engine",
    "callbackPath": "/auth/callback",
    "logoutPath": "/",
    "access": "listed",
    "branding": {
      "theme": "auth-theme.tar.gz", "logo": "logo.svg", "base": "none",
      "tagline": { "en": "Web game engine", "hu": "Webes játékmotor" }
    }
  }
  ```
- `docker-compose.deploy.yml`: az `app` csatlakozik az `auth` hálózathoz (`${AUTH_NETWORK}`, `external`).
- **A fordító nem kaphatja meg a titkokat.** A `compiler` ugyanazt a `.env.production`-t olvassa, és felhasználói
  kódot fordít. A compose-ban `AUTH_CLIENT_SECRET: ""` és `DATABASE_URL: ""` írja felül őket, a
  `compiler/main.ts` szűrője pedig az `AUTH_` nevekre is kiterjed.
- `release.yml`: `auth-theme.tar.gz` csomagolása, a `SHA256SUMS`-ba és a kiadásba.
- Frissítés a szerveren, ebben a sorrendben: mentés → `installer self-update` (≥ 1.2.1) → `installer modules update
  auth` (≥ 1.2.1; az 1.2.0 előtti a `theme` mezőt elutasítja) → Verteron frissítése `--auth-public-url https://<subdomain>`
  → hozzáférés az üzemeltetőnek, majd a többi meghívó (2.1) → régi fiókok átvétele. Meghívni csak a Verteron
  frissítése után lehet, mert az hozza létre a klienst; addig senki nem tud belépni.

## 7. A belépőoldalak kinézete

`server/auth-theme/`: `style.css`, `logo.svg` (álló logó), `fonts/` (Verteron Display a címekhez, Inter a
szöveghez). A VisualDesign.md színei, ferdén vágott panelek, villám elválasztó, CSS-ből rajzolt csillagháttér.
Szkript nem adható hozzá, ezért a WebGL-háttér ott nem fut. Az animált logó kimarad: a szolgáltatás a fájlokat
stílusokat is tiltó szabállyal adja, ami az SVG belső animációját leállíthatja.

## 8. Fejlesztés és tesztek

- `server/scripts/dev-auth.mjs`: kis helyettesítő szolgáltatás ugyanazzal a HTTP-felülettel (`/authorize`,
  `/logout`, `token`, `check`, `end`). Ezt használja a helyi futtatás, a tesztek `Client.register`-e és a CI
  `e2e-session.mjs`-e. Csak külön indítható, a kiadott képbe nem kerül, így az éles kódban nincs kiskapu.
- Tesztek: hozzáférés nélküli fiók, visszavonás nyitott munkamenet alatt (`access_revoked`), `error=access_denied`; hibás vagy újrahasznált `state` és `code`; minden `reason`; kiesés a türelmi időn belül és túl; 401 utáni
  szünet; `next` más oldalra; fiókátvétel jó és rossz jelszóval, azonos e-maillel; CSP a kijelentkezésnél;
  `BASE_PATH`; migráció meglévő adatokon.
- Egy kézi próba a valódi `auth` 1.2.1 képpel, hogy a helyettesítő és az igazi ne térjen el.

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
| 3 | `auth-theme`, képernyőképek CI-ből | web |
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
