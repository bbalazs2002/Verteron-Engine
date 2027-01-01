# Running your own server

The Verteron app is a web service in a Docker image: accounts, projects, saves and the editor. A second image, the
compiler service, builds game code. This page is for running the whole editor; to publish a finished game you
only need [a web server](export-and-hosting.md).

> Verteron is **experimental**. Make a backup before every update.

## What you need

- A Linux server with Docker and Docker Compose.
- PostgreSQL.
- A subdomain with HTTPS and a reverse proxy.
- For building game code: about 3 GB of disk for the compiler image, and up to 1.5 GB of memory while it compiles.

## Install

The releases are made for the [Installer](https://github.com/bbalazs2002/Installer) (0.6.1 or newer). It downloads
a release, checks it, asks for the settings, prepares the database and starts the services. Its README describes
the first setup.

After the installation:

1. Point the reverse proxy to the app's port. The Installer prints the settings for Apache. Keep the
   `Cross-Origin-*` headers that the app sends: the editor does not start without them.
2. Open `https://<subdomain>/healthz`. It answers with the status `ok` and the version.
3. Create your account on the site. On a private server, then set `VERTERON_REGISTRATION` to `closed`.

## Settings

| Setting | Default | Meaning |
|---|---|---|
| `VERTERON_REGISTRATION` | `open` | `closed`: nobody can create a new account |
| `VERTERON_STORAGE_QUOTA_MB` | `1024` | storage of a new account |
| `VERTERON_MANUAL_SAVES` | `5` | manual saves kept per project |
| `COMPILER_SECRET` | made by the Installer | shared password of the app and the compiler service |

The [server README](../../server/README.md) lists every setting, including those for development.

## Without the compiler service

The compiler is optional. Without it the editor works, and game code is built with the [SDK](sdk.md) on the
developers' computers.

## Backups

The data is in two places: the PostgreSQL database, and the `blobs` folder with the project files. Back up both
together. The compile cache does not need a backup.
