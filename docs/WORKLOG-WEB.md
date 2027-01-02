# Verteron Engine — Web Work Log

Tasks and state of the **website** work (the pages of the app service), so that it can resume in a new
session. The engine, SDK and editor have their own session and log: [WORKLOG.md](WORKLOG.md), whose
conventions also apply here. Visual rules: [design/VisualDesign.md](design/VisualDesign.md).

## How to resume

1. Read this file, then the "Conventions" and "Open items" of `WORKLOG.md`.
2. Work on the branch **`web`**, in its own worktree: `/var/dev/VerteronEngine/.claude/worktrees/web`.
   The main folder stays on `main` for the engine session: never switch its branch or edit files there.
   If the worktree is missing: `git worktree add .claude/worktrees/web web` in the main folder.
3. Take over the engine session's changes: `git fetch origin && git merge origin/main`.
4. Build and test (in `server/`; Node.js from `/opt/emsdk/node/*/bin`; check `free -h` first, never a build
   and a browser together):
   ```bash
   npm ci && npx tsc -p client/tsconfig.json && npm run build && npm test
   VERTERON_BLOB_DIR=<temp dir> VERTERON_COOKIE_SECURE=false HOST=127.0.0.1 PORT=<free port> npm start
   ```
   Without `DATABASE_URL` the data is in memory. The website runs without a web editor build; only the
   editor page needs `VERTERON_EDITOR_DIR`.
5. CI starts by hand only (WORKLOG.md, step 5). For the website:
   `gh workflow run ci.yml --ref web -f server=true -f website=true`; add `-f web=true` when the change touches
   the editor page, the bridge, page transitions or the Dockerfile. It tests the branch, so merge `origin/main` first.
6. At the end of each step: update this file, commit, push `web`.

## Scope

Confirmed by the user (2027-01-01).

| Area | Files |
|---|---|
| Website (this session) | `server/views/`, `server/public/css/`, `server/src/routes/pages.ts`, `server/client/site.ts`, `server/client/projectImport*.ts`, `server/client/browserCheck/`, their tests |
| Shared (small changes, mention them in the pull request) | the rest of `server/src/` (API, services, auth, database, security headers), `server/migrations/`, `server/scripts/build-client.mjs`, `server/package.json`, `docs/design/` |
| Engine session | `engine/`, `editor/`, `runtime/`, `sdk/`, `web/` (HTML shells), `server/client/editor/`, `server/src/routes/editor.ts`, `server/src/compiler/`, `server/src/export/`, `deploy/`, versions and releases, `WORKLOG.md` |

## What exists (2027-01-01, v0.8.2)

Node.js, TypeScript, Fastify, server-rendered EJS, one stylesheet, no UI framework.

| Page | View | Content |
|---|---|---|
| `/` | `landing.ejs` | hero, screenshot, short blocks that link to the subpages; signed-in users see it too |
| `/features` | `features.ejs` | what the engine can do, and what is missing |
| `/docs`, `/docs/<page>` | `docs-index.ejs`, `docs-page.ejs` | the user guide, rendered from `docs/guide/*.md` at build time (`scripts/site-content.mjs`) |
| `/download` | `download.ejs` | three SDK versions (`deploy/sdk-releases.txt`: the latest stable and the two before it, or the three newest), own server, source code |
| `/browser-check` | `browser-check.ejs` | client-side check of WebGPU, WASM threads and browser features, copyable report |
| `/login`, `/auth/callback` | `sign-in-problem.ejs` | to the Installer's `auth` module and back; no form here |
| `/projects` | `projects.ejs` | create, import zip, rename, delete, engine version dialog, storage use |
| `/account` | `account.ejs` | storage, link to the central profile, taking over an old account's projects |
| errors | `error.ejs` | status and message |

Rules to keep:

- Strict CSP on the site pages (`src/http/security.ts`): no inline scripts or styles, nothing from other origins.
- Every form of a signed-in user carries `_csrf`; links start with `base` (optional `BASE_PATH`).
- Files the pages load are copied by `scripts/build-client.mjs`; `public/js`, `brand` and `fonts` are ignored by git.
- Design tokens come from VisualDesign.md; Verteron Display only for titles and the wordmark; UI text is English.

## Tasks

### Done

- [x] 2027-01-01: reviewed the repository; created the `web` branch, its worktree and this log.

- [x] 2027-01-01 (pull request 1, merged): landing blocks, `/features`, `/docs`, `/download`; the user guide
      `docs/guide/` and the README; font URLs under `BASE_PATH`, with a test that crawls the public pages; CI
      screenshots (artifact `verteron-site`).

- [x] 2027-01-01 (pull request 2, merged): the engine and the editor are marked experimental too. The labels come from
      `deploy/stable-releases.txt`, which the release workflows read as well.
- [x] 2027-01-01 (pull request 3, merged): the futuristic look (user): half hull, half wireframe 3D bodies, star field with
      a warp start, lightning and slanted dividers, cut panels, arrival animations. Rules: VisualDesign.md section 4; code:
      `client/space/`, `site.css`. The landing page no longer promises 2D games (2D mode is M10).

### In review (pull request from `web`, for the release after 0.9.0)

- [x] The sign-in pages' logo runs only its idle loop (user, 2027-01-02): with the intro the form looked like a loading
      screen. `verteron-logo-dark-loop.svg`, made from the animated logo by `tools/logo/make_loop_svg.mjs`; a server
      test keeps the two in step. Reaches the sign-in pages with the next release (`auth-theme.tar.gz`).
- [x] The site's texts and the guide checked against 0.9.0 (user, 2027-01-02): entity clipboard, Code Editor panel,
      *Force rebuild*, the rebuild after an engine update, an expired session while editing, sign-out everywhere, the
      public address at installation, browser versions as in the browser check.

### Released in 0.9.0 (pull request 7)

- [x] The animated logo's first frames were wrong now and then (user, 2027-01-01): the grid's bending was an SVG
      `<animate>`, whose clock could start before that of the CSS animations. It is CSS now too; frames stepped in the
      loader renderer's way are identical to the old ones.

- [x] Central sign-in with the Installer's `auth` module (user, 2027-01-02), as planned in
      [design/CentralAuth.md](design/CentralAuth.md). Left: step 6 (release, server update, invitations) and step 7
      (a later release drops the old passwords). It touches files of the engine session: `deploy/`, `release.yml`,
      `client/editor/` (the CSRF token after a new sign-in), `src/routes/editor.ts`, `src/compiler/main.ts`.

Text for the next release's notes (the engine session writes `deploy/release-notes.md`). It needs a minor version:

> Central sign-in:
>
> - **Needs Installer 1.3.0 and its `auth` module 1.3.0.** The update asks for the site's public address
>   (`--auth-public-url https://<subdomain>`).
> - People sign in with the central account (password and authenticator app), by invitation only:
>   `installer auth invite add verteron --email ADDRESS`. **Nobody can sign in until they are invited, the maintainer
>   too.**
> - Everybody signs in again. Projects of earlier accounts are taken over on the *Account* page.
> - *Sign out* signs out of every application on the device. `VERTERON_REGISTRATION` is gone.
> - When a session ends while the editor is open, signing in on another tab lets the next save through.
> - New migration `0002_central_auth.sql`; a new release file, `auth-theme.tar.gz`.

### Merged for the release after 0.8.5 (pull requests 5 and 6)

- [x] CI by hand, in selectable parts; the website's pictures no longer need the engine build (user, 2027-01-01).
- [x] Signed-in users see the landing page too (user, 2027-01-01): no redirect to *Projects*, the top bar's logo leads
      there, and the hero offers *Open your projects*. Signing in still leads to *Projects*.

### Merged for the release after 0.8.3 (pull request 4)

- [x] The animated logo opens the landing page (user, 2027-01-01).
- [x] Top menu: slashes between the entries, the current page highlighted (user, 2027-01-01).
- [x] Download page: three SDK versions and a link to all of them on GitHub (user, 2027-01-01).

Text for the next release's notes (the engine session writes `deploy/release-notes.md`):

> Website:
>
> - The landing page opens with the animated logo; *Stop animations* and reduced motion show the still one.
> - Top menu: slashes between the entries, the current page highlighted.
> - Download page: three SDK versions (the latest stable and the two before it; the three newest while none is
>   stable) and a link to all releases.

Pitfall: v0.8.3 could not open projects, because `@view-transition` in `site.css` made the browser abort a transition
into the editor and the editor shell took that for a fatal error (fixed in `web/editor-shell.html`, 21e4791). The
website's checks did not follow the way from *Projects* into the editor.

### Next

- [ ] An automatic check that opens a project from the *Projects* page, so that website changes cannot break it unseen.

- [ ] When the user declares a release stable: its tag goes into `deploy/stable-releases.txt` before it is built
      (the site and the release workflows read it); update the
      experimental notes in README, `docs/guide/` (`getting-started`, `game-code`, `sdk`, `self-hosting`) and
      `sdk/README.md`.

### Noticed in the review

- There was no password reset, email change or account deletion: the central sign-in service has them now.

## Decisions

| Date | Decision |
|---|---|
| 2027-01-01 | The website is developed in its own session and on its own branch; this file is its log (user). |
| 2027-01-01 | Authentication will move to a central Installer module, so the current sign-in, registration and account features stay as they are (user). |
| 2027-01-01 | The site may be split into subpages; the landing page holds only short blocks that point to them (user). |
| 2027-01-01 | Every SDK version before v1.0.0 is experimental; v1.0.0 will be the first stable one (user). |
| 2027-01-01 | Marking the published `sdk-v0.*` GitHub releases as experimental is done by the engine session, not here (user). |
| 2027-01-01 | Every release of the engine, editor and SDK is experimental unless the user explicitly asks for it to be stable, also after v1.0.0 (user, in the engine session). |
| 2027-01-02 | Verteron is not an open service yet: accounts by invitation only, and a central account needs a separate invitation to Verteron (`access: "listed"`) (user). |
| 2027-01-02 | *Sign out* uses the auth module's default: it ends the central sign-in on that device, not only Verteron's (user). |
| 2027-01-02 | Applications with `access: "all"` are open, so people invited to Verteron may use them too (user). |
| 2027-01-02 | Inviting a new person and connecting an existing central user to an application should work nearly the same way, for the inviter and the invited alike; requested from the auth module as A1 (user). |
