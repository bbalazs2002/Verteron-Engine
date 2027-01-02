# Update request for the Installer's `auth` module

From: Verteron Engine. Date: 2027-01-02. Checked against: Installer 1.2.0, `auth` 1.2.0 (documents and source).
Context: [design/CentralAuth.md](design/CentralAuth.md) (Hungarian).

Nothing here blocks Verteron's move to the module. A1 is needed before Verteron can offer public registration again;
A2 closes a trap for every application that looks at the e-mail address.

| # | Request | Priority |
|---|---|---|
| A1 | Self-registration, per application | high |
| A2 | Say whether the e-mail address is verified; verify changes | high |
| A3 | `Cancel` returns to the application | medium |
| A4 | Tell an application about deleted accounts | medium |
| A5 | A way back to the application from the setup and the profile | medium |
| A6 | Minimum module version in `deploy.json` | low |
| A7 | Animated SVG logos | low |

## A1. Self-registration, per application

**Today:** only a maintainer creates accounts (`installer auth user add`).
**Problem:** Verteron is a public website where anybody can create an account today.
**Request:** an opt-in setting, `modules.auth.registration`: `"closed"` (default, as now), `"request"` or `"open"`.

- `request`: the person enters a name and an address; a maintainer approves (`installer auth request
  list|approve|reject`), which makes the usual invite link. Needs no outgoing mail.
- `open`: the service sends the link to the address, so this mode needs SMTP settings (`installer auth config`), and
  the service is no longer free of outgoing connections. Without SMTP it must be refused, not silently unverified.
- The sign-in page of such an application shows a *Create account* link, and `/authorize` accepts `screen=register`
  to open it directly. The original `/authorize` request survives the registration.
- An account made this way must not open the other applications with `access: "all"` unasked: for example, it gets
  only the application it registered through.
- The page must not reveal whether an address has an account; requests are limited per IP address.

## A2. Verified e-mail addresses

**Today:** `POST /profile/email` stores any free address after the password and code; the new address is never
confirmed. Applications receive it as `user.email`, without a hint.
**Problem:** an application that links existing accounts, invitations or permissions by e-mail can be taken over: a
person sets their address to somebody else's. (Verteron does not link by e-mail for this reason.)
**Request:**

1. `user.emailVerified` (boolean) in the answers of `/token` and `/session/check`: false after an unconfirmed change.
   An address entered by the maintainer may count as verified, if the documentation says so.
2. A sentence in the client contract: identify people by `id` only, never by `email`.
3. With SMTP (A1): the change takes effect after a link sent to the new address is opened.

## A3. `Cancel` returns to the application

**Today:** *Cancel* on the `connect` page leads to `/profile`; "no access" is a final page of the service.
**Request:** *Cancel* redirects to `redirect_uri?error=access_denied&state=...` (as in OAuth 2.0), and the "no access"
page gets a link that does the same. Only after the client and the redirect address were accepted.

## A4. Deleted accounts

**Today:** an application learns of a deletion only from `/session/check`, so only if a session was open.
**Problem:** the projects and files of a deleted account stay in Verteron for ever.
**Request:** `POST /api/v1/users/check` with `{"ids": [...]}` (at most 100) that answers `active`, `disabled`,
`unlinked` or `deleted` for each. An id that was never linked to the calling client is answered `unknown`, so that
nothing about other applications leaks.

## A5. A way back to the application

**Today:** after the setup, *Sign in* leads to `/login` and then to the profile, unless `branding.homepage` is set. A
release cannot set it: `deploy.json` is the same for every installation and does not know the public address.
**Request:**

1. For an installed application `homepage` defaults to its public address (`appUrl`, which the module knows), and
   may be a path on it (`"/login"`).
2. `/profile?client_id=<client>` shows a *Back to <application>* link to that address.

## A6. Minimum module version

**Today:** a release that uses `branding.theme` fails on `auth` 1.1.0 with "unknown field(s): theme".
**Request:** an optional `minVersion` in a module's section of `deploy.json`, read by the core, with the answer
"needs auth 1.2.0 or later: installer modules update auth". The same for the core itself would help too.

## A7. Animated SVG logos

**Today:** brand files are served with `default-src 'none'; sandbox`, which can stop the inline `<style>` of an SVG.
**Request:** add `style-src 'unsafe-inline'` for `image/svg+xml` only. Scripts stay forbidden, and the files are
already checked for them. Verteron serves its own logo with the same policy.
