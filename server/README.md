# Verteron app service

Web pages (landing, features, download, documentation, accounts, projects, browser check), the project API and the editor page. Node.js 26.15.1 (pinned, see below), TypeScript, Fastify,
EJS, PostgreSQL. Design: [docs/Architecture.md](../docs/Architecture.md) sections 12–13 and 15.

## Develop

```bash
npm ci
npm run build          # tsc + browser bundles (public/js), brand files and fonts
npm test               # memory store; PostgreSQL too with VERTERON_TEST_DATABASE_URL (drops its schema!)
VERTERON_EDITOR_DIR=../build/web-release/editor VERTERON_BLOB_DIR=/tmp/vt-blobs \
  VERTERON_COOKIE_SECURE=false npm start
```

Without `DATABASE_URL` the service keeps everything in memory (development only).

## Configuration

| Variable | Default | Meaning |
|---|---|---|
| `PORT`, `HOST` | `2580`, `0.0.0.0` | listen address |
| `DATABASE_URL` | – | PostgreSQL; migrations run at start |
| `BASE_PATH` | `/` | optional path prefix behind a proxy that strips it (the deployment uses its own subdomain) |
| `VERTERON_BLOB_DIR` | `/data/blobs` | project files (content-addressed) and the CSRF key |
| `VERTERON_EDITOR_DIR` | – | the built web editor (`index.html`, `index.js`, `index.wasm`, `brand/`) |
| `VERTERON_PLAYER_DIR` | – | the built player (`build/web-release/runtime`) that game exports contain (served at `/player-app/`) |
| `VERTERON_COOKIE_SECURE` | `true` | `Secure` session cookie (HTTPS) |
| `VERTERON_TRUST_PROXY` | `true` | trust `X-Forwarded-*` from the reverse proxy |
| `VERTERON_REGISTRATION` | `open` | `closed`: no new accounts |
| `VERTERON_SESSION_DAYS` | `30` | sliding session lifetime |
| `VERTERON_STORAGE_QUOTA_MB` | `1024` | quota of a new account |
| `VERTERON_MANUAL_SAVES` | `5` | manual saves per project |
| `VERTERON_AUTH_RATE` | `10` | sign-in/registration attempts per minute and address |
| `COMPILER_URL` | – | the compiler service (e.g. `http://compiler:2581`); unset: game code builds answer `unavailable` |
| `COMPILER_SECRET` | – | shared token with the compiler service (at least 32 characters) |

### Compiler service (`src/compiler/`, image `verteron-compiler`)

Compiles a project's `src/` into a game module (Architecture 11.3). No dependencies but Node and the
pinned Emscripten image; started as `node /opt/verteron/compiler/main.js`.

| Variable | Default | Meaning |
|---|---|---|
| `PORT` | `2581` | listen port (internal network only) |
| `COMPILER_SECRET` | – | required, the token the app service sends (`Authorization: Bearer`) |
| `COMPILER_CACHE_DIR` | `/cache` | object file cache (a bind mount in deployment; LRU) |
| `COMPILER_CACHE_MB` | `512` | cache size limit |
| `COMPILER_UNIT_TIMEOUT_S` | `60` | time limit per compiled file |
| `VERTERON_SDK_DIR` | `/opt/verteron/sdk` | SDK headers, `module-imports.txt` and `module-flags.json` |

The same code is the SDK's `vt` tool (`src/compiler/vt.ts`, local mode: the developer's environment, the
Emscripten cache may be filled on first use). `node scripts/package-sdk.mjs <out>` assembles the SDK package
(`sdk/README.md`), `sdk/smoke.sh <package>` tests it; a tag `sdk-vX.Y.Z` (= `sdk/VERSION`) publishes it.

Tests: `npm test` runs the source policy tests; the real compile test runs when `EMSDK` points to an
emsdk (`EMSDK=/opt/emsdk node --test dist/test/compiler.test.js`).

## Layout

- `src/` server: `http/` (app, security headers, CSRF), `routes/` (pages, editor page, API), `auth/`,
  `services/` (projects, saves, blobs, uploads, builds, maintenance), `repositories/` (PostgreSQL +
  memory), `storage/` (blob store), `db/` (migrations), `compiler/` (the compiler service and the SDK's `vt` tool).
- `client/` browser code: `editor/` (bridge, working copy, sync, local folder, Monaco, ZIP, builds), `site.ts`.
- `views/` EJS pages, `public/css/`, `public/img/` (screenshots from the CI artifacts), `migrations/`, `scripts/`
  (bundling, SDK package, CI session helper).
- `generated/site.json` (ignored by git): the documentation pages, rendered from `docs/guide/*.md`, and the SDK version
  (`sdk/VERSION`), made by `npm run build` (`scripts/site-content.mjs`). A new guide page must be added to `PAGES`
  there.

## Node.js version

Pinned exactly in four places that CI checks against each other: `.node-version` (CI and local tools),
`package.json` `engines`, and the `NODE_IMAGE` tag + digest in `Dockerfile` and `Dockerfile.compiler`.
The compiler image's Emscripten (`EMSDK_IMAGE`) must match `toolchain/emsdk-version`. Upgrading Node is a
separate maintenance task: change all three (and `@types/node`), then run the full CI.

## Image and deployment

`docker build -f server/Dockerfile -t verteron:<version> --build-arg VERSION=<version> .` from the
repository root after the web editor build;
`docker build -f server/Dockerfile.compiler -t verteron-compiler:<version> --build-arg VERSION=<version> .`
for the compiler (`deploy/compiler-smoke.sh verteron-compiler:<version>` checks it). Both images are slim and flattened
into one layer: the app image drops npm, corepack, the Node.js headers and the development-only files of
its dependencies; the compiler image takes from the official Emscripten image only the files a side-module
build uses (clang, wasm-ld, wasm-opt, llvm-objcopy, llvm-cxxfilt, Clang's headers, the Python driver, and a
cache filled by building the starter game) and runs them on the slim Node.js image with Python 3. Its last
build step compiles the starter game with the cache frozen, so a file the subset lacks fails the build. If a
future Emscripten needs another tool, add it to the copy list in `Dockerfile.compiler`. Deployment through
the Installer: `deploy/deploy.json` (schema 2: two images, the compiler is an optional service),
`deploy/docker-compose.deploy.yml`, `server/migrations/migrations.txt`.
