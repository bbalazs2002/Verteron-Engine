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
| `/` | `landing.ejs` | hero only (logo, lead, sign-in/register, WGSL sample); signed-in users go to `/projects` |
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

### In progress (user, 2027-01-01)

- [ ] **Landing page and subpages:** the landing page is made of short blocks only, each linking to a subpage with
      the details (features, screenshots, documentation, SDK download, GitHub link).
- [ ] **Paths:** the font URLs must respect `BASE_PATH`; check every other path of the site too.
- [ ] **User documentation:** write and update it, the README above all.
- [ ] **SDK versions are marked experimental** wherever the site and the documentation show them; the first
      stable version will be v1.0.0.

### Noticed in the review (from reading the code, nothing changed or decided)

- The font URLs in `site.css` are fixed to `/static/…`, so they miss `BASE_PATH` (no effect on the current
  deployment at the root path).
- There is no password reset, email change or account deletion, in the pages or the routes. Stays as it is: see
  Decisions.
- The landing page is a single hero: no features, screenshots, documentation, SDK download or GitHub link.
- VisualDesign.md section 5 says the top bar uses the `.woff2` of Verteron Display; the pages load the TTF.
- The README's status still says that M4 is next.

## Decisions

| Date | Decision |
|---|---|
| 2027-01-01 | The website is developed in its own session and on its own branch; this file is its log (user). |
| 2027-01-01 | Authentication will move to a central Installer module, so the current sign-in, registration and account features stay as they are (user). |
| 2027-01-01 | The site may be split into subpages; the landing page holds only short blocks that point to them (user). |
| 2027-01-01 | Every SDK version before v1.0.0 is experimental; v1.0.0 will be the first stable one (user). |
