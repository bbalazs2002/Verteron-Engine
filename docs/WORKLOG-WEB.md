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
5. CI runs on pushes to `main` and on pull requests, **not** on a push to `web`: open a pull request
   to get it.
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
| `/` | `landing.ejs` | hero, screenshot, short blocks that link to the subpages; signed-in users go to `/projects` |
| `/features` | `features.ejs` | what the engine can do, and what is missing |
| `/docs`, `/docs/<page>` | `docs-index.ejs`, `docs-page.ejs` | the user guide, rendered from `docs/guide/*.md` at build time (`scripts/site-content.mjs`) |
| `/download` | `download.ejs` | SDK (version from `sdk/VERSION`), own server, source code |
| `/browser-check` | `browser-check.ejs` | client-side check of WebGPU, WASM threads and browser features, copyable report |
| `/login`, `/register` | `login.ejs`, `register.ejs` | email and password; registration can be closed |
| `/projects` | `projects.ejs` | create, import zip, rename, delete, engine version dialog, storage use |
| `/account` | `account.ejs` | storage, change password, sign out the other sessions |
| errors | `error.ejs` | status and message |

Rules to keep:

- Strict CSP on the site pages (`src/http/security.ts`): no inline scripts or styles, nothing from other origins.
- Every form of a signed-in user carries `_csrf`; links start with `base` (optional `BASE_PATH`).
- Files the pages load are copied by `scripts/build-client.mjs`; `public/js`, `brand` and `fonts` are ignored by git.
- Design tokens come from VisualDesign.md; Verteron Display only for titles and the wordmark; UI text is English.

## Tasks

### Done

- [x] 2027-01-01: reviewed the repository; created the `web` branch, its worktree and this log.

### In review (user's request of 2027-01-01, pull request from `web`)

- [x] **Landing page and subpages:** short blocks on `/` that lead to `/features`, `/docs`, `/docs/<page>` and
      `/download`; screenshots from the CI artifacts in `server/public/img/`.
- [x] **Paths:** the font URLs are relative to the stylesheet. Checked: pages, redirects, cookie, the editor page and
      its bridge, Monaco, project import; only the fonts were wrong. `sitePages.test.ts` follows every link, image
      and anchor of the public pages with and without a `BASE_PATH`.
- [x] **User documentation:** `docs/guide/` (7 pages, read on GitHub and on the site), a new README, `sdk/README.md`
      and `server/README.md` updated.
- [x] **SDK marked experimental** on the site, in the README, the guide and `sdk/README.md`. The site's label goes
      away by itself when `sdk/VERSION` is 1.0.0.
- [ ] Look at the CI screenshots (artifact `verteron-site`), then merge.

### Next

- [ ] When the editor's Play release keys change to Shift+Esc (engine session, WORKLOG.md), update
      `docs/guide/editor.md`.
- [ ] When SDK 1.0.0 is released, remove the experimental notes from README, `docs/guide/` (`sdk.md`,
      `game-code.md`) and `sdk/README.md`.

### Noticed in the review

- There is no password reset, email change or account deletion. Stays as it is: see Decisions.

## Decisions

| Date | Decision |
|---|---|
| 2027-01-01 | The website is developed in its own session and on its own branch; this file is its log (user). |
| 2027-01-01 | Authentication will move to a central Installer module, so the current sign-in, registration and account features stay as they are (user). |
| 2027-01-01 | The site may be split into subpages; the landing page holds only short blocks that point to them (user). |
| 2027-01-01 | Every SDK version before v1.0.0 is experimental; v1.0.0 will be the first stable one (user). |
| 2027-01-01 | Marking the published `sdk-v0.*` GitHub releases as experimental is done by the engine session, not here (user). |
