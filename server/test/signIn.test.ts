// The central sign-in (Architecture 13.2) against the stand-in for the Installer's auth module: the way there and
// back, the minute-by-minute check, outages, old accounts and the maintainer's commands.

import assert from "node:assert/strict";
import { randomBytes } from "node:crypto";
import { after, before, beforeEach, describe, test } from "node:test";

import { runAdmin } from "../src/admin.js";
import { hashPassword } from "../src/auth/passwordHash.js";
import { OUTAGE_GRACE_MS } from "../src/auth/sessionService.js";
import { loadAuthConfig } from "../src/config.js";
import { Client, createTestApp, localPath, type TestApp } from "./helpers.js";

const MINUTE = 60_000;
const CHEAP = { memoryKiB: 64, passes: 1, parallelism: 1 };

let t: TestApp;
before(async () => { t = await createTestApp(); });
after(async () => { await t.close(); });
beforeEach(() => {
    t.auth.mode = "up";
    t.advance(2 * MINUTE); // past the pause an earlier outage left
});

const me = (client: Client) => client.json<{ id: string; email: string; name: string; csrfToken: string; code?: string }>("GET", "/api/me");

describe("signing in", () => {
    test("/login leads to the service with PKCE and a state, and the callback opens the wanted page", async () => {
        const client = new Client(t.app);
        const start = await client.request("GET", "/login?next=/projects%3Fa=1");
        assert.equal(start.statusCode, 303);
        const url = new URL(String(start.headers.location));
        assert.equal(url.origin + url.pathname, `${t.auth.config.publicUrl}/authorize`);
        assert.equal(url.searchParams.get("redirect_uri"), "http://verteron.test/auth/callback");
        assert.match(String(start.headers["set-cookie"]), /^vt_signin_[0-9a-f]{16}=.*HttpOnly; SameSite=Lax/);
        assert.ok(!String(start.headers["set-cookie"]).includes(url.searchParams.get("state")!));

        const back = await client.request("GET", localPath(t, t.auth.visit(url.href, t.auth.addUser({ name: "Ann" }))));
        assert.equal(back.statusCode, 303);
        assert.equal(back.headers.location, "/projects?a=1");
        assert.match(String(back.headers["set-cookie"]), /vt_session=[^;]+;.*HttpOnly; SameSite=Lax/);
        assert.deepEqual(client.cookieNames(), ["vt_session"], "the flow's cookie is gone");
        assert.equal((await me(client)).body.name, "Ann");
        assert.equal((await client.request("GET", "/login")).headers.location, "/projects");
        assert.equal((await client.request("GET", "/register")).headers.location, "/login");
    });

    test("no open redirect", async () => {
        for (const next of ["//evil.example/", "https://evil.example/", "/\\evil.example"]) {
            assert.equal((await new Client(t.app).signIn(t, t.auth.addUser(), next)).headers.location, "/projects", next);
        }
    });

    test("a callback this browser did not start, a changed state, a used code and an old sign-in are refused", async () => {
        const victim = new Client(t.app);
        const start = await new Client(t.app).request("GET", "/login");
        const callback = localPath(t, t.auth.visit(String(start.headers.location), t.auth.addUser()));
        assert.equal((await victim.request("GET", callback)).statusCode, 400);

        const client = new Client(t.app);
        const own = await client.request("GET", "/login");
        const good = localPath(t, t.auth.visit(String(own.headers.location), t.auth.addUser()));
        assert.equal((await client.request("GET", good.replace(/state=./, "state=~"))).statusCode, 400);
        const cookie = client.cookie;
        assert.equal((await client.request("GET", good)).statusCode, 303);
        const again = await t.app.inject({ method: "GET", url: good, headers: { cookie } });
        assert.equal(again.statusCode, 400);
        assert.match(again.body, /already used/);

        const slow = new Client(t.app);
        const late = localPath(t, t.auth.visit(String((await slow.request("GET", "/login")).headers.location), t.auth.addUser()));
        t.advance(11 * MINUTE);
        assert.equal((await slow.request("GET", late)).statusCode, 400);
        for (const c of [victim, slow]) assert.deepEqual(c.cookieNames().filter((n) => n === "vt_session"), []);
    });

    test("two tabs can sign in at the same time", async () => {
        const client = new Client(t.app);
        const user = t.auth.addUser();
        const starts = [await client.request("GET", "/login?next=/projects"), await client.request("GET", "/login?next=/account")];
        const targets = [];
        for (const s of starts) targets.push((await client.request("GET", localPath(t, t.auth.visit(String(s.headers.location), user)))).headers.location);
        assert.deepEqual(targets, ["/projects", "/account"]);
    });

    test("without an invitation the page says so, and nothing is created", async () => {
        const client = new Client(t.app);
        const refused = await client.signIn(t, t.auth.addUser({ access: false }), "/account");
        assert.equal(refused.statusCode, 403);
        assert.match(refused.body, /Invitation needed/);
        assert.match(refused.body, /href="\/login\?next=%2Faccount"/);
        assert.deepEqual(client.cookieNames(), []);
    });

    test("the same person is the same user, known by the id and not by the address", async () => {
        const user = t.auth.addUser({ email: "one@example.com" });
        const first = new Client(t.app);
        await first.signIn(t, user);
        user.email = "two@example.com";
        const second = new Client(t.app);
        await second.signIn(t, user);
        assert.equal((await me(second)).body.id, (await me(first)).body.id);
        assert.equal((await me(second)).body.email, "two@example.com");
        const other = await Client.signedIn(t, { email: "two@example.com" });
        assert.notEqual((await me(other)).body.id, (await me(second)).body.id);
    });

    test("two first sign-ins at once make one user", async () => {
        const user = t.auth.addUser();
        const clients = [new Client(t.app), new Client(t.app)];
        await Promise.all(clients.map((c) => c.signIn(t, user)));
        assert.equal((await me(clients[0]!)).body.id, (await me(clients[1]!)).body.id);
    });
});

describe("signing out", () => {
    test("ends the session here and sends the browser to the service's sign-out", async () => {
        const client = await Client.signedIn(t);
        const out = await client.form("/logout", { _csrf: client.csrf });
        assert.equal(out.statusCode, 303);
        const url = new URL(String(out.headers.location));
        assert.equal(url.origin + url.pathname, `${t.auth.config.publicUrl}/logout`);
        assert.equal(url.searchParams.get("redirect_uri"), "http://verteron.test/");
        assert.equal(url.searchParams.get("client_id"), "verteron");
        assert.deepEqual(client.cookieNames(), []);
        assert.equal((await client.request("GET", "/projects")).statusCode, 302);
    });

    test("the pages let the form be redirected to the service, and nowhere else", async () => {
        const policy = String((await t.app.inject({ method: "GET", url: "/" })).headers["content-security-policy"]);
        assert.ok(policy.endsWith(`form-action 'self' ${t.auth.config.publicUrl}`), policy);
    });

    test("needs the CSRF token", async () => {
        const client = await Client.signedIn(t);
        client.csrf = "";
        assert.equal((await client.form("/logout", {})).statusCode, 403);
    });
});

describe("checking the session", () => {
    test("asks once a minute, and one request at a time", async () => {
        const client = await Client.signedIn(t);
        const checks = () => t.auth.calls.filter((c) => c === "/session/check").length;
        const start = checks();
        await me(client);
        assert.equal(checks(), start);
        t.advance(MINUTE);
        await Promise.all([me(client), me(client), me(client)]);
        assert.equal(checks(), start + 1);
        await client.request("GET", "/static/css/site.css");
        t.advance(MINUTE);
        await client.request("GET", "/static/css/site.css");
        assert.equal(checks(), start + 1, "files need no session");
    });

    test("a new name and address arrive with the check", async () => {
        const user = t.auth.addUser({ name: "Before" });
        const client = new Client(t.app);
        await client.signIn(t, user);
        Object.assign(user, { name: "After", email: "after@example.com", emailVerified: false });
        assert.equal((await me(client)).body.name, "Before");
        t.advance(MINUTE);
        assert.deepEqual(await me(client).then((r) => [r.body.name, r.body.email]), ["After", "after@example.com"]);
    });

    for (const reason of ["logout", "device_logout", "unlinked", "user_disabled", "user_deleted", "expired"]) {
        test(`ends the session: ${reason}`, async () => {
            const user = t.auth.addUser();
            const client = new Client(t.app);
            await client.signIn(t, user);
            t.auth.endSessions(user.id, reason);
            t.advance(MINUTE);
            assert.equal((await me(client)).status, 401);
            const page = await client.request("GET", "/projects");
            assert.equal(page.headers.location, "/login?next=%2Fprojects");
        });
    }

    test("a withdrawn access ends the open session; the projects stay", async () => {
        const user = t.auth.addUser();
        const client = new Client(t.app);
        await client.signIn(t, user);
        await client.refreshCsrf();
        await client.json("POST", "/api/projects", { name: "Kept" });
        user.access = false;
        t.advance(MINUTE);
        assert.equal((await me(client)).status, 401);
        user.access = true;
        const back = new Client(t.app);
        await back.signIn(t, user);
        assert.deepEqual((await back.json<Array<{ name: string }>>("GET", "/api/projects")).body.map((p) => p.name), ["Kept"]);
    });
});

describe("when the service cannot be reached", () => {
    test("work goes on for ten minutes, then 503 without losing the session", async () => {
        const client = await Client.signedIn(t);
        t.auth.mode = "down";
        t.advance(MINUTE);
        assert.equal((await client.json("POST", "/api/projects", { name: "Saved" })).status, 201);
        t.advance(OUTAGE_GRACE_MS);
        const refused = await me(client);
        assert.deepEqual([refused.status, refused.body.code], [503, "auth_unavailable"]);
        for (const url of ["/projects", "/account", "/login", "/editor/x"]) assert.equal((await client.request("GET", url)).statusCode, 503, url);
        assert.equal((await client.request("GET", "/")).statusCode, 200);
        t.auth.mode = "up";
        t.advance(MINUTE);
        assert.equal((await me(client)).status, 200);
    });

    test("nobody waits for it again and again", async () => {
        const client = await Client.signedIn(t);
        t.auth.mode = "down";
        t.advance(MINUTE);
        const before = t.auth.calls.length;
        for (let i = 0; i < 5; ++i) assert.equal((await me(client)).status, 200);
        assert.equal(t.auth.calls.length, before + 1);
        t.advance(6000);
        await me(client);
        assert.equal(t.auth.calls.length, before + 2);
    });

    test("a refused client secret is not tried more than once a minute (five tries lock the client)", async () => {
        const client = await Client.signedIn(t);
        t.auth.mode = "refuse";
        t.advance(MINUTE);
        const before = t.auth.calls.length;
        await me(client);
        t.advance(50_000);
        await me(client);
        assert.equal(t.auth.calls.length, before + 1);
        const health = JSON.parse((await t.app.inject({ method: "GET", url: "/healthz" })).body) as { status: string; auth: boolean };
        assert.deepEqual([health.status, health.auth], ["ok", false]);
    });

    test("a sign-in then ends with an explanation, and signing out still works", async () => {
        const signed = await Client.signedIn(t);
        const client = new Client(t.app);
        t.auth.mode = "down";
        const response = await client.signIn(t, t.auth.addUser());
        assert.equal(response.statusCode, 503);
        assert.match(response.body, /cannot be reached/);
        t.advance(MINUTE + OUTAGE_GRACE_MS);
        assert.equal((await signed.form("/logout", {})).statusCode, 303);
        t.auth.mode = "up";
        t.advance(MINUTE);
        assert.equal((await me(signed)).status, 401);
    });

    test("without the AUTH_* variables the public pages work and signing in answers 503", async () => {
        const bare = await createTestApp({ auth: null });
        try {
            assert.equal((await bare.app.inject({ method: "GET", url: "/" })).statusCode, 200);
            assert.equal((await bare.app.inject({ method: "GET", url: "/healthz" })).statusCode, 200);
            assert.equal((await bare.app.inject({ method: "GET", url: "/login" })).statusCode, 503);
            assert.equal((await bare.app.inject({ method: "GET", url: "/auth/callback?code=x&state=y" })).statusCode, 503);
            assert.equal((await bare.app.inject({ method: "GET", url: "/api/me" })).statusCode, 401);
        } finally {
            await bare.close();
        }
    });
});

describe("accounts from before the central sign-in", () => {
    const password = "correct horse battery";
    const oldAccount = async (email: string, projects = 1, quota = 1) => {
        const user = await t.ctx.store.users.create(email, quota);
        await t.ctx.store.identities.create(user.id, "password", email.toLowerCase(), await hashPassword(password, CHEAP));
        for (let i = 0; i < projects; ++i) await t.ctx.store.projects.create(user.id, `Old ${i}`, "0.1.0");
        return user;
    };
    const address = () => `old${randomBytes(4).toString("hex")}@example.com`;
    const names = async (c: Client) => (await c.json<Array<{ name: string }>>("GET", "/api/projects")).body.map((p) => p.name).sort();

    test("nothing is moved by itself; a confirmed address moves the projects without a password", async () => {
        const email = address();
        const old = await oldAccount(email, 2, 5_000_000_000);
        const client = await Client.signedIn(t, { email });
        assert.deepEqual(await names(client), []);
        assert.match((await client.request("GET", "/projects")).body, /#old-projects/);
        assert.match((await client.request("GET", "/account")).body, /with 2 projects/);
        const moved = await client.form("/account/old-projects", { _csrf: client.csrf, own: "yes" });
        assert.equal(moved.headers.location, "/projects");
        assert.deepEqual(await names(client), ["Old 0", "Old 1"]);
        assert.equal(await t.ctx.store.users.byId(old.id), null);
        assert.equal((await t.ctx.store.users.byId((await me(client)).body.id))?.storageQuotaBytes, 5_000_000_000);
    });

    test("an address the person typed in proves nothing", async () => {
        const email = address();
        await oldAccount(email);
        const thief = await Client.signedIn(t, { email, emailVerified: false });
        const page = (await thief.request("GET", "/account")).body;
        assert.doesNotMatch(page, /older Verteron account has your/);
        assert.match(page, /Old password/);
        assert.equal((await thief.form("/account/old-projects", { _csrf: thief.csrf, own: "yes" })).statusCode, 404);
        assert.equal((await thief.form("/account/old-projects", { _csrf: thief.csrf, email, password: "a guess" })).statusCode, 401);
        assert.deepEqual(await names(thief), []);
    });

    test("the old address and password move the projects to any account, once", async () => {
        const email = address();
        await oldAccount(email);
        const client = await Client.signedIn(t);
        const form = { _csrf: client.csrf, email: email.toUpperCase(), password };
        assert.equal((await client.form("/account/old-projects", { ...form, _csrf: "x" })).statusCode, 303, "the header's token counts");
        assert.deepEqual(await names(client), ["Old 0"]);
        assert.equal((await client.form("/account/old-projects", form)).statusCode, 401);
    });

    test("a server without old accounts does not mention them", async () => {
        const fresh = await createTestApp();
        try {
            const client = await Client.signedIn(fresh);
            assert.doesNotMatch((await client.request("GET", "/account")).body, /old account/);
            assert.doesNotMatch((await client.request("GET", "/projects")).body, /old-projects/);
        } finally {
            await fresh.close();
        }
    });

    test("the maintainer moves them by the central account's id", async () => {
        const email = address();
        await oldAccount(email);
        const user = t.auth.addUser();
        await assert.rejects(runAdmin(t.ctx, ["claim", email, user.id]), /has not signed in/);
        const client = new Client(t.app);
        await client.signIn(t, user);
        await runAdmin(t.ctx, ["claim", email, user.id]);
        assert.deepEqual(await names(client), ["Old 0"]);
        await assert.rejects(runAdmin(t.ctx, ["claim", email, user.id]), /no old account/);
    });
});

describe("the maintainer's list", () => {
    test("shows deleted accounts, and removes only those, after a confirmation", async () => {
        const gone = t.auth.addUser();
        const here = t.auth.addUser();
        for (const user of [gone, here]) {
            const client = new Client(t.app);
            await client.signIn(t, user);
            await client.refreshCsrf();
            await client.json("POST", "/api/projects", { name: "Mine" });
        }
        t.auth.deleteUser(gone.id);
        const lines = await runAdmin(t.ctx, ["accounts"]);
        assert.ok(lines.some((l) => l.startsWith(`deleted  ${gone.id}`) && l.includes("1 projects")));
        assert.ok(lines.some((l) => l.startsWith(`active  ${here.id}`)));
        await assert.rejects(runAdmin(t.ctx, ["accounts", "remove", here.id, "--confirm", here.id]), /is active, not deleted/);
        await assert.rejects(runAdmin(t.ctx, ["accounts", "remove", gone.id]), /repeat the id/);
        await runAdmin(t.ctx, ["accounts", "remove", gone.id, "--confirm", gone.id]);
        assert.ok(!(await runAdmin(t.ctx, ["accounts"])).some((l) => l.includes(gone.id)));
        await assert.rejects(runAdmin(t.ctx, ["accounts", "remove", gone.id, "--confirm", gone.id]), /no account/);
        await assert.rejects(runAdmin(t.ctx, ["nonsense"]), /Usage/);
    });
});

describe("settings", () => {
    const all = {
        AUTH_PUBLIC_URL: "https://auth.example.com/",
        AUTH_API_URL: "http://auth:2591",
        AUTH_CLIENT_ID: "verteron",
        AUTH_CLIENT_SECRET: "s",
        AUTH_REDIRECT_URI: "https://app.example.com/sub/auth/callback",
    };
    test("all five variables or none", () => {
        assert.equal(loadAuthConfig({}), null);
        assert.throws(() => loadAuthConfig({ ...all, AUTH_CLIENT_SECRET: "" }), /AUTH_CLIENT_SECRET must be set/);
        assert.throws(() => loadAuthConfig({ ...all, AUTH_REDIRECT_URI: "https://app.example.com/other" }), /must end with/);
        assert.throws(() => loadAuthConfig({ ...all, AUTH_API_URL: "auth:2591" }), /http/);
        const config = loadAuthConfig(all);
        assert.equal(config?.publicUrl, "https://auth.example.com");
        assert.equal(config?.homeUrl, "https://app.example.com/sub/");
    });
});
