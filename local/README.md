# Local test environment

Verteron from the checked-out sources on your own computer, to try changes before a release. It runs the
same app service, editor and player as a release, with a stand-in for the sign-in service (any email address
signs in, no password) and its own PostgreSQL. **It is never part of a release**: the release images are built
from `server/Dockerfile` and `server/Dockerfile.compiler`, whose build context list (`.dockerignore`) sends
nothing from `local/`, and the release assets do not include this folder.

## Requirements

- Docker Desktop (Windows, macOS) or Docker Engine with Compose v2 (Linux).
- About 6 GB of disk for the images and the build cache (plus about 3 GB with the compiler).
- A browser with WebGPU (current Chrome or Edge).

## Start

From the repository root (Windows PowerShell):

```powershell
git pull
.\local\start.ps1            # build what changed and start
```

Then open <http://localhost:8080> and sign in with any email address (for example `dev@example.com`). The same
address always gets the same account, so its projects stay across restarts.

The first build takes 15–30 minutes: it downloads the Emscripten image and compiles the whole engine. Later
builds reuse the build cache: after a small change only the changed files compile again (a few minutes).

Without PowerShell: `docker compose -f local/compose.yml up -d --build`.

### Game code builds (optional)

```powershell
.\local\start.ps1 -Compiler
```

This also builds and starts the compiler service (from the release's own `server/Dockerfile.compiler`; a large
image, the first build takes long). Without it the editor works, but *Build game code* reports that the server
has no compiler.

Without PowerShell, set `COMPILER_URL=http://compiler:2581` and a `COMPILER_SECRET` of at least 32 characters,
then `docker compose -f local/compose.yml --profile compiler up -d --build`.

## Everyday use

| What | Command |
|---|---|
| Logs of the app | `docker compose -f local/compose.yml logs -f app` |
| Stop (data kept) | `docker compose -f local/compose.yml down` |
| Start again without building | `.\local\start.ps1 -NoBuild` |
| Delete all local data (projects, accounts) | `docker compose -f local/compose.yml down -v` |
| Drop the build cache (a clean engine build) | `docker builder prune` |

Another branch: `git switch <branch>`, then `.\local\start.ps1`.

## What differs from a real installation

- Sign-in: the stand-in from the tests (`server/test/devAuth.ts`), no passwords, no invitations.
- Plain HTTP on `localhost` (secure cookies off). Ports 8080 (app) and 2590 (sign-in) on 127.0.0.1 only.
- The app image keeps its development files (it is not slimmed like the release image).
