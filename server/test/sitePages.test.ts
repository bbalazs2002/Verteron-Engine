// The public pages: every link and asset on them exists, also under a BASE_PATH, and the SDK is marked
// experimental until 1.0.0.

import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { after, before, describe, test } from "node:test";
import { fileURLToPath } from "node:url";

import { isExperimental, loadSiteContent, sdkDownloads, sdkRelease } from "../src/services/siteContent.js";
import { Client, createTestApp, type TestApp } from "./helpers.js";

const PAGES = ["/", "/features", "/download", "/docs", "/browser-check"];

for (const base of ["", "/verteron"]) {
    describe(`public pages (base path "${base}")`, () => {
        let t: TestApp;
        before(async () => { t = await createTestApp({ base }); });
        after(async () => { await t.close(); });

        // What a browser behind the prefix-stripping proxy would request.
        const get = (url: string) => {
            assert.ok(url.startsWith(`${base}/`), `${url} leaves the base path`);
            return t.app.inject({ method: "GET", url: url.slice(base.length) });
        };

        test("links, images, scripts and anchors resolve", async () => {
            const bodies = new Map<string, string>();
            const queue = PAGES.map((p) => base + p);
            const anchors: Array<{ from: string; path: string; id: string }> = [];
            while (queue.length > 0) {
                const url = queue.pop()!;
                if (bodies.has(url) || url === `${base}/login`) continue; // leads to the sign-in service
                const response = await get(url);
                assert.equal(response.statusCode, 200, url);
                const html = String(response.headers["content-type"]).startsWith("text/html");
                bodies.set(url, html ? response.body : "");
                if (!html) continue;
                assert.doesNotMatch(response.body, /<script(?![^>]*\ssrc=)|<style|\sstyle="/, `${url}: inline code breaks the CSP`);
                for (const [, raw] of response.body.matchAll(/(?:href|src)="([^"]*)"/g)) {
                    const target = new URL(raw!, `http://site.test${url}`);
                    if (target.host !== "site.test") continue;
                    if (target.hash) anchors.push({ from: url, path: target.pathname, id: target.hash.slice(1) });
                    queue.push(target.pathname);
                }
            }
            assert.ok([...bodies.keys()].filter((u) => u.startsWith(`${base}/docs/`)).length >= 7, "the guide pages are linked");
            for (const a of anchors) assert.ok(bodies.get(a.path)!.includes(`id="${a.id}"`), `${a.from} links to a missing ${a.path}#${a.id}`);
        });

        test("the engine is marked experimental", async () => {
            assert.match((await get(`${base}/`)).body, /tag-experimental/);
            assert.match((await get(`${base}/docs`)).body, /\(experimental\)/);
        });

        test("the animated logo may style itself but not run scripts", async () => {
            const logo = await get(`${base}/static/brand/verteron-logo-dark-animated.svg`);
            assert.equal(logo.statusCode, 200);
            assert.doesNotMatch(logo.body, /<animate|<set\b/, "SVG animation elements run on another clock than the CSS keyframes: the grid bent too early");
            assert.match(String(logo.headers["content-security-policy"]), /default-src 'none'; style-src 'unsafe-inline'/);
            assert.doesNotMatch(String((await get(`${base}/`)).headers["content-security-policy"]), /unsafe-inline/);
        });

        test("the menu marks the current page", async () => {
            const current = async (url: string) => [...(await get(base + url)).body.split("</header>")[0]!.matchAll(/href="([^"]*)" aria-current="page"/g)].map((m) => m[1]);
            assert.deepEqual(await current("/features"), [`${base}/features`]);
            assert.deepEqual(await current("/docs/sdk"), [`${base}/docs`]);
            assert.deepEqual(await current("/auth/callback?state=x"), [`${base}/login`]);
            assert.deepEqual(await current("/"), []);
        });

        test("signed-in users see the landing page, with the way to their projects", async () => {
            const user = await Client.signedIn(t);
            const response = await user.request("GET", "/");
            assert.equal(response.statusCode, 200);
            assert.match(response.body, /Open your projects/);
            assert.doesNotMatch(response.body, /invited people|\/login"/);
            assert.match(response.body, new RegExp(`class="brand" href="${base}/"`));
        });

        test("an unknown documentation page is a 404", async () => {
            assert.equal((await get(`${base}/docs/nope`)).statusCode, 404);
        });
    });
}

describe("user guide", () => {
    test("links to repository files on GitHub point to files that exist", async () => {
        const site = await loadSiteContent(fileURLToPath(new URL("../../", import.meta.url)));
        const files = site.guide.flatMap((g) => [...g.html.matchAll(/href="[^"]*\/blob\/main\/([^"#]+)/g)].map((m) => m[1]!));
        assert.ok(files.length > 0);
        for (const file of files) assert.ok(existsSync(fileURLToPath(new URL(`../../../${file}`, import.meta.url))), `${file} is missing`);
    });
});

describe("SDK release", () => {
    test("a version is experimental unless it was declared stable", () => {
        for (const v of ["v0.8.1", "v1.0.0", "sdk-v1.0.0"]) assert.equal(isExperimental(v, []), true, v);
        assert.equal(isExperimental("v1.0.0", ["v1.0.0"]), false);
        assert.equal(isExperimental("sdk-v1.0.0", ["v1.0.0"]), true);
    });

    test("the download page offers the latest stable version and the two before it, or the three newest", () => {
        const offered = (versions: string[], stable: string[]) =>
            sdkDownloads(versions.map((v) => sdkRelease("https://example.test/repo", v, stable.map((s) => `sdk-v${s}`)))).map((r) => r.version);
        assert.deepEqual(offered(["0.8.1", "0.8.0", "0.7.0", "0.6.0"], []), ["0.8.1", "0.8.0", "0.7.0"]);
        assert.deepEqual(offered(["1.0.0", "0.9.0", "0.8.1", "0.8.0"], ["1.0.0"]), ["1.0.0", "0.9.0", "0.8.1"]);
        assert.deepEqual(offered(["1.2.0", "1.1.0", "1.0.0", "0.9.0"], ["1.1.0", "1.0.0"]), ["1.1.0", "1.0.0", "0.9.0"]);
    });

    test("deploy/sdk-releases.txt starts with sdk/VERSION", async () => {
        const version = readFileSync(new URL("../../../sdk/VERSION", import.meta.url), "utf8").trim();
        const listed = (await loadSiteContent(fileURLToPath(new URL("../..", import.meta.url)))).sdk.version;
        assert.equal(listed, version, "a new SDK version goes on top of deploy/sdk-releases.txt");
    });

    test("links to the release's files", () => {
        const sdk = sdkRelease("https://example.test/repo", "0.8.1", []);
        assert.equal(sdk.zip, "https://example.test/repo/releases/download/sdk-v0.8.1/verteron-sdk-0.8.1.zip");
    });
});
