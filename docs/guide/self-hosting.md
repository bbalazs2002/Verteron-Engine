# Running your own server

The Verteron app is a web service in a Docker image: accounts, projects, saves and the editor. A second image, the
compiler service, builds game code. This page is for running the whole editor; to publish a finished game you
only need [a web server](export-and-hosting.md).

> Verteron is **stable** since 1.0.0. Make a backup before every update all the same.

## What you need

- A Linux server with Docker and Docker Compose.
- PostgreSQL, and a sign-in service. The Installer's `database` and `auth` modules set both up.
- A subdomain with HTTPS and a reverse proxy, and one more for the sign-in service.
- For building game code: about 3 GB of disk for the compiler image, and up to 1.5 GB of memory while it compiles.

## Install

The releases are made for the [Installer](https://github.com/bbalazs2002/Installer) (1.3.0 or newer, with its `auth`
module 1.3.0 or newer). It downloads a release, checks it, asks for the settings, prepares the database and starts
the services. Its README describes the first setup, including the sign-in service, which comes first. Verteron then
needs its own public address (`--auth-public-url https://<subdomain>`): the sign-in leads back there.

After the installation:

1. Point the reverse proxy to the app's port. The Installer prints the settings for Apache. Keep the
   `Cross-Origin-*` headers that the app sends: the editor does not start without them.
2. Open `https://<subdomain>/healthz`. It answers with the status `ok` and the version.
3. Invite yourself, then the others: see below.

## Who can sign in

People sign in with the Installer's central sign-in service (password and authenticator app). An account there is not
enough: each person, you too, needs an invitation to Verteron. The command prints a link that you send them; it works
for new and for existing accounts.

```bash
installer auth invite add verteron --email ann@example.com     # a new invitation
installer auth invite list verteron                            # pending, accepted and expired ones
installer auth access revoke verteron ann@example.com          # no longer allowed; the projects stay
```

*Sign out* on the site signs the person out of every application on that device.

### Updating from a version with its own accounts

Everybody signs in again, with an invitation. The projects of an earlier account move to the new one on the **Account**
page, under *Projects from an old account*: with one click if the invitation was for the same email address, otherwise
with the old email and password. Commands for the maintainer:

```bash
docker exec verteron-app-1 node dist/src/admin.js accounts                       # accounts, projects, storage
docker exec verteron-app-1 node dist/src/admin.js claim OLD_EMAIL CENTRAL_ID     # the old password is lost
docker exec verteron-app-1 node dist/src/admin.js accounts remove ID --confirm ID  # a deleted central account
```

`installer auth user show EMAIL` prints the central id. If accounts were made while the `auth` module was older than
1.3.0, check their addresses first (`installer auth user list`): it treats them as confirmed even if the person
changed them.

## Settings

| Setting | Default | Meaning |
|---|---|---|
| `VERTERON_STORAGE_QUOTA_MB` | `1024` | storage of a new account |
| `VERTERON_MANUAL_SAVES` | `5` | manual saves kept per project |
| `COMPILER_SECRET` | made by the Installer | shared password of the app and the compiler service |
| `AUTH_*` | made by the Installer | the sign-in service; without them the site works, but nobody can sign in |

The [server README](../../server/README.md) lists every setting, including those for development.

## Without the compiler service

The compiler is optional. Without it the editor works, and game code is built with the [SDK](sdk.md) on the
developers' computers.

## Backups

The data is in two places: the PostgreSQL database, and the `blobs` folder with the project files. Back up both
together. The compile cache does not need a backup.
