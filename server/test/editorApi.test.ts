// The editor outlives its session: after a sign-in in another tab it goes on with the new session's CSRF token.

import assert from "node:assert/strict";
import { after, before, describe, test } from "node:test";

import { Api, ApiError } from "../client/editor/api.js";
import { Client, createTestApp, type TestApp } from "./helpers.js";

describe("the editor's API client", () => {
    let t: TestApp;
    let browser: Client; // the cookies all tabs share
    const realFetch = globalThis.fetch;
    before(async () => {
        t = await createTestApp();
        globalThis.fetch = async (input, init = {}) => {
            const url = String(input);
            if (!url.startsWith("/api")) return realFetch(input, init);
            const headers = (init.headers ?? {}) as Record<string, string>;
            browser.csrf = ""; // only what the client itself sends
            const r = await browser.request(init.method ?? "GET", url, init.body as string | undefined, undefined, headers);
            return new Response(r.body === "" ? null : r.body, { status: r.statusCode });
        };
    });
    after(async () => {
        globalThis.fetch = realFetch;
        await t.close();
    });

    test("a save works again after the session ended and the same person signed in", async () => {
        const user = t.auth.addUser();
        browser = new Client(t.app);
        await browser.signIn(t, user);
        const me = (await browser.json<{ id: string; csrfToken: string }>("GET", "/api/me")).body;
        const editor = new Api("/api", me.csrfToken, me.id);
        await editor.json("POST", "/projects", { name: "One" });

        t.auth.endSessions(user.id, "logout");
        t.advance(60_000);
        await assert.rejects(editor.json("POST", "/projects", { name: "Two" }), (e: ApiError) => e.code === "unauthenticated");
        await browser.signIn(t, user);
        await editor.json("POST", "/projects", { name: "Two" });
        assert.equal((await editor.json<unknown[]>("GET", "/projects")).length, 2);
    });

    test("another person's session is not used", async () => {
        browser = new Client(t.app);
        await browser.signIn(t, t.auth.addUser());
        const me = (await browser.json<{ id: string; csrfToken: string }>("GET", "/api/me")).body;
        const editor = new Api("/api", me.csrfToken, me.id);
        browser = await Client.signedIn(t);
        await assert.rejects(editor.json("POST", "/projects", { name: "X" }), (e: ApiError) => e.code === "other_account");
        assert.deepEqual(await editor.json("GET", "/projects"), []);
    });
});
