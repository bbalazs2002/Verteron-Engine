# Verteron app service

Web pages (accounts, projects), the project API and the editor page. Node.js 26.15.1 (pinned, see below), TypeScript, Fastify,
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
| `VERTERON_COOKIE_SECURE` | `true` | `Secure` session cookie (HTTPS) |
| `VERTERON_TRUST_PROXY` | `true` | trust `X-Forwarded-*` from the reverse proxy |
| `VERTERON_REGISTRATION` | `open` | `closed`: no new accounts |
| `VERTERON_SESSION_DAYS` | `30` | sliding session lifetime |
| `VERTERON_STORAGE_QUOTA_MB` | `1024` | quota of a new account |
| `VERTERON_MANUAL_SAVES` | `5` | manual saves per project |
| `VERTERON_AUTH_RATE` | `10` | sign-in/registration attempts per minute and address |

## Layout

- `src/` server: `http/` (app, security headers, CSRF), `routes/` (pages, editor page, API), `auth/`,
  `services/` (projects, saves, blobs, uploads, maintenance), `repositories/` (PostgreSQL + memory),
  `storage/` (blob store), `db/` (migrations).
- `client/` browser code: `editor/` (bridge, working copy, sync, local folder, Monaco, ZIP), `site.ts`.
- `views/` EJS pages, `public/css/`, `migrations/`, `scripts/` (bundling, CI session helper).

## Node.js version

Pinned exactly in three places that CI checks against each other: `.node-version` (CI and local tools),
`package.json` `engines`, and the `NODE_IMAGE` tag + digest in the `Dockerfile`. Upgrading Node is a
separate maintenance task: change all three (and `@types/node`), then run the full CI.

## Image and deployment

`docker build -f server/Dockerfile -t verteron:<version> --build-arg VERSION=<version> .` from the
repository root after the web editor build. Deployment through the Installer: `deploy/deploy.json`,
`deploy/docker-compose.deploy.yml`, `server/migrations/migrations.txt`.
