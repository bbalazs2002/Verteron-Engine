// The browser check page: it renders for visitors and signed-in users, is linked from the landing page and
// the top bar, and its WebAssembly feature probes are valid modules (Node.js supports every feature they test).

import assert from "node:assert/strict";
import { after, before, describe, test } from "node:test";

import { WASM_PROBES } from "../client/browserCheck/wasmProbes.js";
import { Client, createTestApp, type TestApp } from "./helpers.js";

// The ES2023 library of the server build does not declare WebAssembly; Node.js has it.
const wasm = (globalThis as unknown as { WebAssembly: { validate(bytes: Uint8Array): boolean } }).WebAssembly;

describe("browser check", () => {
    let t: TestApp;
    before(async () => {
        t = await createTestApp();
    });
    after(async () => t.close());

    test("the page renders the check container and its script", async () => {
        const response = await t.app.inject({ method: "GET", url: "/browser-check" });
        assert.equal(response.statusCode, 200);
        assert.equal(response.headers["cross-origin-embedder-policy"], "require-corp"); // isolation is part of the check
        assert.match(response.body, /id="browser-check"/);
        assert.match(response.body, /id="check-groups"/);
        assert.match(response.body, /id="copy-report"/);
        assert.match(response.body, /src="\/static\/js\/browser-check\.js\?v=0\.1\.0-test"/);
        assert.match(response.body, /data-version="0\.1\.0-test"/);
    });

    test("signed-in users can open it too", async () => {
        const user = await Client.register(t.app);
        const response = await user.request("GET", "/browser-check");
        assert.equal(response.statusCode, 200);
        assert.match(response.body, /id="browser-check"/);
    });

    test("the landing page and the top bar link to it", async () => {
        const response = await t.app.inject({ method: "GET", url: "/" });
        assert.equal(response.statusCode, 200);
        const links = response.body.match(/href="\/browser-check"/g) ?? [];
        assert.equal(links.length, 2);
    });

    test("the WebAssembly probes validate, and a broken one does not", () => {
        for (const [name, bytes] of Object.entries(WASM_PROBES)) {
            assert.equal(wasm.validate(new Uint8Array(bytes)), true, name);
        }
        assert.equal(wasm.validate(new Uint8Array(WASM_PROBES.threads.slice(0, -1))), false);
    });
});
