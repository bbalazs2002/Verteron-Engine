# Update request for the Installer's `auth` module

From: Verteron Engine. Date: 2027-01-02. Checked against: Installer 1.2.1, `auth` 1.2.1 (documents and source).
Context: [design/CentralAuth.md](design/CentralAuth.md) (Hungarian).

Verteron is not an open service: a person needs an invitation to Verteron itself, a central account is not enough. It
will therefore use `access: "listed"`. Nothing here blocks the move to the module, but until A1 every invitation takes
two commands, and until A4 a person invited to Verteron may also be able to open other applications.

The sign-out needs nothing new: `/logout?client_id=...` already ends the central sign-in on the device.

| # | Request | Priority |
|---|---|---|
| A1 | Invitation to an application | high |
| A2 | Say whether the e-mail address is verified; verify changes | high |
| A3 | A refusal returns to the application; *Use another account* | high |
| A4 | An account invited to one application does not open the others | high |
| A5 | Tell an application about deleted accounts | medium |
| A6 | A way back to the application from the setup and the profile | medium |
| A7 | Minimum module version in `deploy.json` | low |
| A8 | Animated SVG logos | low |
| A9 | Self-registration, per application | later |

## A1. Invitation to an application

**Today:** `user add --app <client>` only gives the setup page the look of the application. It does not grant access
to a `listed` client; that takes a second command, `access grant`. Somebody who already has an account cannot be invited
at all: `user add` answers "already exists", and `access grant` makes no link. The menu cannot grant access.
**Problem:** if the second command is forgotten, the person finishes the setup and then meets "No access".
**Request:** `installer auth invite <client> --email ADDRESS [--name NAME]`, also in the menu:

- No account with this address: creates the account and the setup link as now, and grants the access in the same
  transaction.
- There is an account: makes a one-time link that expires like the setup link. The person signs in, sees which
  application invites them, and accepts; only then is the access granted. The link works only for the invited
  account; another account gets *Use another account* (A3).
- Both end at the application (A6), with the link between account and application already made, so that the *connect*
  question is not asked again.
- `installer auth invite list <client>` shows the pending, accepted and expired invitations, `invite renew` makes a new
  link and ends the old one, `invite revoke` ends a pending one. `access revoke` stays for accepted ones.
- For a `listed` client, `user add --app` should grant the access too, or at least print that it did not.

## A2. Verified e-mail addresses

**Today:** `POST /profile/email` stores any free address after the password and code; the new address is never
confirmed. Applications receive it as `user.email`, without a hint.
**Problem:** an application that links existing accounts, invitations or permissions by e-mail can be taken over: a
person sets their address to somebody else's. (Verteron does not link by e-mail for this reason.)
**Request:**

1. `user.emailVerified` (boolean) in the answers of `/token` and `/session/check`: false after an unconfirmed change.
   An address entered by the maintainer may count as verified, if the documentation says so.
2. A sentence in the client contract: identify people by `id` only, never by `email`.
3. With SMTP (A9): the change takes effect after a link sent to the new address is opened.

## A3. A refusal returns to the application; *Use another account*

**Today:** "No access" is a final page of the service, without the look of the application, a link back or a way to
sign out. *Cancel* on the `connect` page leads to `/profile`.
**Problem:** with `listed` this page becomes an everyday one: every central account without an invitation ends there.
A person with two accounts cannot switch on it, and each new *Sign in* leads to the same page.
**Request:**

1. Both cases offer a way back that redirects to `redirect_uri?error=access_denied&state=...` (as in OAuth 2.0), so the
   application can explain that an invitation is needed. Only after the client and the address were accepted.
2. The "No access" page wears the look of the application, names the signed-in account, and has a *Use another account*
   button: it signs out of the device and continues the same `/authorize` request at the sign-in page.

## A4. An account invited to one application does not open the others

**Today:** `access: "all"` means every account of the service. Somebody invited only to Verteron has an account, so
they can also open every installed application with `all`. The mode comes from the release of each application; for an
installed one, the maintainer has no command to change it.
**Request:**

1. An account made for an application (A1) is limited to the applications it was granted; `all` means every account
   that is not limited. `user add` without `--app` makes an unlimited account, as now, and existing accounts stay
   unlimited. `installer auth user limit|unlimit <email>` changes it.
2. The maintainer can tighten the mode of an installed application (`installer auth client access <client> listed`),
   and updates keep that choice. A release must not be able to loosen it from `listed` to `all` unnoticed.

## A5. Deleted accounts

**Today:** an application learns of a deletion only from `/session/check`, so only if a session was open.
**Problem:** the projects and files of a deleted account stay in Verteron for ever.
**Request:** `POST /api/v1/users/check` with `{"ids": [...]}` (at most 100) that answers `active`, `disabled`,
`unlinked` or `deleted` for each. An id that was never linked to the calling client is answered `unknown`, so that
nothing about other applications leaks.

## A6. A way back to the application

**Today:** after the setup, *Sign in* leads to `/login` and then to the profile, unless `branding.homepage` is set. A
release cannot set it: `deploy.json` is the same for every installation and does not know the public address.
**Request:**

1. For an installed application `homepage` defaults to its public address (`appUrl`, which the module knows), and
   may be a path on it (`"/login"`).
2. `/profile?client_id=<client>` shows a *Back to <application>* link to that address.

## A7. Minimum module version

**Today:** a release that uses `branding.theme` fails on `auth` 1.1.0 with "unknown field(s): theme".
**Request:** an optional `minVersion` in a module's section of `deploy.json`, read by the core, with the answer
"needs auth 1.2.0 or later: installer modules update auth". The same for the core itself would help too.

## A8. Animated SVG logos

**Today:** brand files are served with `default-src 'none'; sandbox`, which can stop the inline `<style>` of an SVG.
**Request:** add `style-src 'unsafe-inline'` for `image/svg+xml` only. Scripts stay forbidden, and the files are
already checked for them. Verteron serves its own logo with the same policy.

## A9. Self-registration, per application

**Today:** only a maintainer creates accounts (`installer auth user add`).
**Not needed now:** Verteron stays invite only. This would be needed if it became an open service.
**Request:** an opt-in setting, `modules.auth.registration`: `"closed"` (default, as now), `"request"` or `"open"`.

- `request`: the person enters a name and an address; a maintainer approves (`installer auth request
  list|approve|reject`), which makes the usual invite link. Needs no outgoing mail.
- `open`: the service sends the link to the address, so this mode needs SMTP settings (`installer auth config`), and
  the service is no longer free of outgoing connections. Without SMTP it must be refused, not silently unverified.
- The sign-in page of such an application shows a *Create account* link, and `/authorize` accepts `screen=register`
  to open it directly. The original `/authorize` request survives the registration.
- An account made this way must not open the other applications with `access: "all"` unasked: it is limited as
  in A4.
- The page must not reveal whether an address has an account; requests are limited per IP address.
