Install or update with the [Installer](https://github.com/bbalazs2002/Installer) (0.4.0 or newer):
the release carries `deploy.json`, `docker-compose.deploy.yml`, `image.tar.gz`,
`image-compiler.tar.gz`, `migrations.txt` and `SHA256SUMS`.

## New in 0.0.2: game code (M5)

- Projects get a C++ game module (`src/**`): a starter `src/game.cpp` is written into new projects.
  *Build game code* (Ctrl+B) or *Build on save* compiles it on the server and the editor hot-reloads
  it; compile errors appear in the Output Log.
- A second service, **compiler** (image `verteron-compiler`), runs the Emscripten toolchain in a
  read-only, network-isolated container (limits: 1.5 GiB RAM, 1.5 CPU). It is optional: stop it with
  `installer service verteron compiler stop`; the editor then reports that builds are unavailable.
- New setting `COMPILER_SECRET` (generated at install, at least 32 characters) shared by the app and
  the compiler. Update from 0.0.1 interactively (menu): the Installer offers to generate it; an
  unattended update stops until it is set.
- New volume `compile_cache` (compiled-unit cache, excluded from backups).

See [docs/WORKLOG.md](https://github.com/bbalazs2002/Verteron-Engine/blob/main/docs/WORKLOG.md) for
what this version contains.
