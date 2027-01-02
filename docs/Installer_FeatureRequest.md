# Update request for the Installer's `auth` module

> **Done:** A1-A7 are in Installer 1.3.0 and `auth` 1.3.0 (2027-01-02), checked in the source. Two parts were left out
> on purpose: confirming a changed address by mail (A2.3, needs SMTP) and a minimum version of the Installer itself
> (A6). Open: A8, only if Verteron becomes an open service. The text below is the request as it was sent.

From: Verteron Engine. Date: 2027-01-02. Checked against: Installer 1.2.1, `auth` 1.2.1 (documents and source).
Context: [design/CentralAuth.md](design/CentralAuth.md) (Hungarian).

Verteron is not an open service: a person needs an invitation to Verteron itself, a central account is not enough. It
will therefore use `access: "listed"`. Nothing here blocks the move to the module, but until A1 inviting a new
person takes two commands, and a person who already has an account cannot be sent an invitation.

Applications with `access: "all"` are open ones, so a person invited to Verteron may use them too; no limit is needed.

The sign-out needs nothing new: `/logout?client_id=...` already ends the central sign-in on the device.

| # | Request | Priority |
|---|---|---|
| A1 | One kind of invitation, for new and existing users | high |
| A2 | Say whether the e-mail address is verified; verify changes | high |
| A3 | A refusal returns to the application; *Use another account* | high |
| A4 | Tell an application about deleted accounts | medium |
| A5 | A way back to the application from the setup and the profile | medium |
| A6 | Minimum module version in `deploy.json` | low |
| A7 | Animated SVG logos | low |
| A8 | Self-registration, per application | later |

## A1. One kind of invitation, for new and existing users

**Today:** the two cases have nothing in common.

| | New person | Has a central account |
|---|---|---|
| Maintainer | `user add --app <client>`, then `access grant` (`--app` only sets the look of the page) | `access grant`; `user add` answers "already exists" |
| Invited person | gets a setup link | gets nothing |

If the second command is forgotten, a new person finishes the setup and then meets "No access". The menu cannot grant
access at all.

**Request:** an invitation belongs to an *application and an address*, and is the same thing in both cases. The
maintainer does not need to know whether the person has an account.

**The maintainer's side.** One command, also in the menu, with the same output (a link and its expiry):

`installer auth invite add <client> --email ADDRESS [--name NAME]`

- It creates only the invitation: no account and no access until the person accepts. `--name` is a suggestion for the
  setup page, and is not used if there is an account.
- `invite list [<client>]` shows pending, accepted and expired ones; `invite renew` makes a new link and ends the old
  one; `invite revoke` ends a pending one. An accepted one is undone with `access revoke`.
- It works for `listed` and `all` clients alike. For `all` it makes the link to the application, without a grant.
- If the address already has access, the command says so and makes no link.

**The invited person's side.** One address (`/invite/<token>`) and one page in the look of the application: "You are
invited to Verteron Engine". Only the middle step differs:

```mermaid
flowchart TD
    L[Open the link] --> P["You are invited to (application)"]
    P --> Q{Does the address have an account?}
    Q -- no --> N[Name, password, authenticator, recovery codes]
    Q -- yes --> S[Sign in, skipped if already signed in]
    N --> A[Accept]
    S --> A
    A --> G[Access and link are made together]
    G --> T[The application, signed in]
```

- The question is decided when the link is opened, not when it is made: two invitations to different applications can
  be pending for a new person; the first creates the account, the second only asks to sign in.
- Accepting stands for the *connect* question, which is not asked again. It makes the access, the link and, for a new
  person, the account usable in one transaction, and uses up the invitation.
- Only the account with the invited address can accept. Somebody signed in with another one gets *Use another account*
  (A3), and the invitation stays valid.
- Both cases end signed in on the device, and continue to the sign-in address of the application (A5).
- Opening the link changes nothing, so a mail program's link preview cannot use it up.
- It expires like the setup link (`INVITE_VALID_HOURS`), and the same rule applies to its storage (only the hash).

`user add` stays for a central account without an application. `user add --app` becomes unnecessary; until it is
removed, it should grant the access to a `listed` client, or print that it did not.

## A2. Verified e-mail addresses

**Today:** `POST /profile/email` stores any free address after the password and code; the new address is never
confirmed. Applications receive it as `user.email`, without a hint.
**Problem:** an application that links existing accounts, invitations or permissions by e-mail can be taken over: a
person sets their address to somebody else's. (Verteron does not link by e-mail for this reason.)
**Request:**

1. `user.emailVerified` (boolean) in the answers of `/token` and `/session/check`: false after an unconfirmed change.
   An address entered by the maintainer may count as verified, if the documentation says so.
2. A sentence in the client contract: identify people by `id` only, never by `email`.
3. With SMTP (A8): the change takes effect after a link sent to the new address is opened.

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

## A8. Self-registration, per application

**Today:** only a maintainer creates accounts (`installer auth user add`).
**Not needed now:** Verteron stays invite only. This would be needed if it became an open service.
**Request:** an opt-in setting, `modules.auth.registration`: `"closed"` (default, as now), `"request"` or `"open"`.

- `request`: the person enters a name and an address; a maintainer approves (`installer auth request
  list|approve|reject`), which makes the usual invite link. Needs no outgoing mail.
- `open`: the service sends the link to the address, so this mode needs SMTP settings (`installer auth config`), and
  the service is no longer free of outgoing connections. Without SMTP it must be refused, not silently unverified.
- The sign-in page of such an application shows a *Create account* link, and `/authorize` accepts `screen=register`
  to open it directly. The original `/authorize` request survives the registration.
- The page must not reveal whether an address has an account; requests are limited per IP address.
