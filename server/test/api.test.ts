// The app service end to end through Fastify's inject: pages, sign-in, CSRF, projects, blobs, saves,
// chunked uploads, quotas, access control, garbage collection, the editor page.

import assert from "node:assert/strict";
import { mkdir, writeFile } from "node:fs/promises";
import path from "node:path";
import { after, before, describe, test } from "node:test";

import { LIMITS } from "../src/services/limits.js";
import { Maintenance } from "../src/services/maintenance.js";
import { injectEditorPage } from "../src/routes/editor.js";
import { Client, createTestApp, sha256, type TestApp } from "./helpers.js";

type Project = { id: string; name: string };
type Save = { id: string; kind: string; label: string; sizeBytes: number };

function manifestOf(files: Array<{ path: string; data: Buffer }>) {
    return { format: 1, files: files.map((f) => ({ path: f.path, hash: sha256(f.data), size: f.data.length })) };
}

describe("app service", () => {
    let t: TestApp;
    before(async () => {
        t = await createTestApp({ manualSaveLimit: 2 });
        await mkdir(t.ctx.config.editorDir, { recursive: true });
        await writeFile(
            path.join(t.ctx.config.editorDir, "index.html"),
            '<html><head><link rel="icon" href="brand/verteron-icon.svg"></head><body><script>var Module = {};</script><script async src=index.js></script></body></html>',
        );
    });
    after(async () => t.close());

    test("health check reports the version", async () => {
        const response = await t.app.inject({ method: "GET", url: "/healthz" });
        assert.equal(response.statusCode, 200);
        assert.deepEqual(JSON.parse(response.body), { status: "ok", version: "0.1.0-test", database: true });
    });

    test("pages carry isolation and security headers", async () => {
        const response = await t.app.inject({ method: "GET", url: "/" });
        assert.equal(response.statusCode, 200);
        assert.equal(response.headers["cross-origin-opener-policy"], "same-origin");
        assert.equal(response.headers["cross-origin-embedder-policy"], "require-corp");
        assert.match(String(response.headers["content-security-policy"]), /script-src 'self'/);
        assert.match(response.body, /Verteron Engine/);
    });

    test("registration, sign-in, wrong password and sign-out", async () => {
        const email = `ann${Date.now()}@example.com`;
        const ann = await Client.register(t.app, email);
        assert.ok(ann.cookie.startsWith("vt_session="));
        const short = new Client(t.app);
        const weak = await short.form("/register", { email: "x@example.com", password: "short", password2: "short" });
        assert.equal(weak.statusCode, 400);
        const duplicate = await new Client(t.app).form("/register", { email: email.toUpperCase(), password: "another long password", password2: "another long password" });
        assert.equal(duplicate.statusCode, 409);
        const wrong = await new Client(t.app).form("/login", { email, password: "not the password" });
        assert.equal(wrong.statusCode, 401);
        const bob = new Client(t.app);
        const ok = await bob.form("/login", { email, password: "correct horse battery", next: "//evil.example/" });
        assert.equal(ok.statusCode, 303);
        assert.equal(ok.headers.location, "/projects"); // no open redirect
        await bob.refreshCsrf();
        const out = await bob.form("/logout", { _csrf: bob.csrf });
        assert.equal(out.statusCode, 303);
        const page = await bob.request("GET", "/projects");
        assert.equal(page.statusCode, 302);
    });

    test("CSRF token and same-origin checks", async () => {
        const user = await Client.register(t.app);
        const noToken = await user.request("POST", "/api/projects", JSON.stringify({ name: "X" }), "application/json", { "x-csrf-token": "wrong" });
        assert.equal(noToken.statusCode, 403);
        const crossSite = await user.request("POST", "/api/projects", JSON.stringify({ name: "X" }), "application/json", { origin: "https://evil.example" });
        assert.equal(crossSite.statusCode, 403);
        const fine = await user.json<Project>("POST", "/api/projects", { name: "X" });
        assert.equal(fine.status, 201);
        const anonymous = await t.app.inject({ method: "GET", url: "/api/projects" });
        assert.equal(anonymous.statusCode, 401);
    });

    test("projects are private to their owner", async () => {
        const owner = await Client.register(t.app);
        const stranger = await Client.register(t.app);
        const { body: project } = await owner.json<Project>("POST", "/api/projects", { name: "  My   game " });
        assert.equal(project.name, "My game");
        assert.equal((await stranger.json("GET", `/api/projects/${project.id}`)).status, 404);
        assert.equal((await stranger.json("DELETE", `/api/projects/${project.id}`)).status, 404);
        assert.equal((await stranger.request("GET", `/editor/${project.id}`)).statusCode, 404);
        const renamed = await owner.json<Project>("PATCH", `/api/projects/${project.id}`, { name: "Renamed" });
        assert.equal(renamed.body.name, "Renamed");
        assert.equal((await owner.json("POST", "/api/projects", { name: "" })).status, 400);
    });

    test("engine version: upgrade, breaking upgrade with a system save, downgrade and unknown versions", async () => {
        const user = await Client.register(t.app);
        const hosted = t.ctx.config.version; // "0.1.0-test": the only engine this server hosts
        const versions = await user.json<{ current: string; supported: string[] }>("GET", "/api/engine/versions");
        assert.deepEqual(versions.body, { current: hosted, supported: [hosted] });
        const { body: project } = await user.json<Project & { engineVersion: string }>("POST", "/api/projects", { name: "Engine" });
        const move = (body: unknown) => user.json<{ code: string; engineVersion: string }>("PUT", `/api/projects/${project.id}/engine`, body);

        assert.equal((await move({ version: hosted })).body.code, "engine_same");
        assert.equal((await move({ version: "9.9.9" })).body.code, "engine_unavailable");
        assert.equal((await move({})).status, 400);

        // Same line (0.1.x): immediate.
        await t.ctx.store.projects.update(project.id, { engineVersion: "0.1.0-old" });
        const upgraded = await move({ version: hosted });
        assert.equal(upgraded.status, 200);
        assert.equal(upgraded.body.engineVersion, hosted);

        // Newer project than the engine: refused.
        await t.ctx.store.projects.update(project.id, { engineVersion: "0.2.0" });
        const down = await move({ version: hosted });
        assert.equal(down.status, 409);
        assert.equal(down.body.code, "engine_downgrade");

        // Breaking (0.0 -> 0.1): asks first, then keeps the latest save as the system save.
        await t.ctx.store.projects.update(project.id, { engineVersion: "0.0.9" });
        const data = Buffer.from("old scene");
        const manifest = manifestOf([{ path: "scenes/main.vtscene", data }]);
        await user.putBlob(project.id, data);
        await user.json("POST", `/api/projects/${project.id}/saves`, { manifest, label: "Mine" });
        const question = await move({ version: hosted });
        assert.equal(question.status, 409);
        assert.equal(question.body.code, "engine_confirm");
        const confirmed = await move({ version: hosted, confirm: true });
        assert.equal(confirmed.body.engineVersion, hosted);
        const saves = await user.json<{ saves: Array<Save & { engineVersion: string }> }>("GET", `/api/projects/${project.id}/saves`);
        const system = saves.body.saves.find((s) => s.kind === "system");
        assert.ok(system);
        assert.equal(system.engineVersion, "0.0.9");
        assert.equal(system.sizeBytes, data.length);

        // The page form: the dialog comes back open with the question, and the confirmed post redirects.
        await t.ctx.store.projects.update(project.id, { engineVersion: "0.0.9" });
        const page = await user.form(`/projects/${project.id}/engine`, { _csrf: user.csrf, version: hosted });
        assert.equal(page.statusCode, 409);
        assert.match(page.body, /data-modal-open/);
        assert.match(page.body, /name="confirm" value="yes"/);
        const done = await user.form(`/projects/${project.id}/engine`, { _csrf: user.csrf, version: hosted, confirm: "yes" });
        assert.equal(done.statusCode, 303);
        const list = await user.request("GET", "/projects");
        assert.match(list.body, /Change engine version/);
        assert.match(list.body, new RegExp(`only engine ${hosted.replace(/\./g, "\\.")}`));
    });

    test("save flow: missing blobs, upload, manual limit, autosave slot, manifest, download", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<Project>("POST", "/api/projects", { name: "Saves" });
        const scene = Buffer.from('{"format":"verteron.scene"}');
        const model = Buffer.from("o rock\nv 0 0 0\n");
        const manifest = manifestOf([{ path: "scenes/main.vtscene", data: scene }, { path: "assets/rock.obj", data: model }]);

        const missing = await user.json<{ missing: string[] }>("POST", `/api/projects/${project.id}/blobs/missing`, { hashes: manifest.files.map((f) => f.hash) });
        assert.equal(missing.body.missing.length, 2);
        const early = await user.json<{ code: string }>("POST", `/api/projects/${project.id}/saves`, { manifest });
        assert.equal(early.status, 409);
        assert.equal(early.body.code, "missing_blobs");

        assert.equal((await user.putBlob(project.id, scene)).statusCode, 201);
        assert.equal((await user.putBlob(project.id, model, sha256("something else"))).statusCode, 422); // hash mismatch
        assert.equal((await user.putBlob(project.id, model)).statusCode, 201);

        const first = await user.json<Save>("POST", `/api/projects/${project.id}/saves`, { manifest, label: "First" });
        assert.equal(first.status, 201);
        assert.equal(first.body.label, "First");
        assert.equal(first.body.sizeBytes, scene.length + model.length);
        await user.json("POST", `/api/projects/${project.id}/saves`, { manifest });
        const third = await user.json<{ code: string }>("POST", `/api/projects/${project.id}/saves`, { manifest });
        assert.equal(third.status, 409);
        assert.equal(third.body.code, "save_limit");

        const a1 = await user.json<Save>("PUT", `/api/projects/${project.id}/saves/autosave`, { manifest });
        const a2 = await user.json<Save>("PUT", `/api/projects/${project.id}/saves/autosave`, { manifest });
        assert.equal(a2.status, 200);
        const list = await user.json<{ saves: Save[]; manualLimit: number }>("GET", `/api/projects/${project.id}/saves`);
        assert.equal(list.body.saves.filter((s) => s.kind === "autosave").length, 1);
        assert.equal(list.body.saves.find((s) => s.kind === "autosave")!.id, a2.body.id);
        assert.notEqual(a1.body.id, a2.body.id);
        assert.equal(list.body.manualLimit, 2);

        const loaded = await user.json<{ manifest: { files: Array<{ path: string; hash: string }> } }>("GET", `/api/projects/${project.id}/saves/${first.body.id}/manifest`);
        assert.equal(loaded.status, 200);
        assert.deepEqual(loaded.body.manifest.files.map((f) => f.path), ["assets/rock.obj", "scenes/main.vtscene"]);
        const blob = await user.request("GET", `/api/projects/${project.id}/blobs/${sha256(model)}`);
        assert.equal(blob.statusCode, 200);
        assert.equal(blob.body, model.toString());
        assert.match(String(blob.headers["cache-control"]), /immutable/);

        // After the save the server has everything: nothing is missing any more.
        const after = await user.json<{ missing: string[] }>("POST", `/api/projects/${project.id}/blobs/missing`, { hashes: [sha256(model)] });
        assert.deepEqual(after.body.missing, []);

        assert.equal((await user.json("DELETE", `/api/projects/${project.id}/saves/${first.body.id}`)).status, 204);
        assert.equal((await user.json("POST", `/api/projects/${project.id}/saves`, { manifest })).status, 201); // room again
    });

    test("a hash alone gives no access to someone else's file", async () => {
        const alice = await Client.register(t.app);
        const mallory = await Client.register(t.app);
        const secret = Buffer.from("alice's secret level design");
        const { body: aliceProject } = await alice.json<Project>("POST", "/api/projects", { name: "A" });
        await alice.putBlob(aliceProject.id, secret);
        await alice.json("POST", `/api/projects/${aliceProject.id}/saves`, { manifest: manifestOf([{ path: "level.txt", data: secret }]) });

        const { body: malloryProject } = await mallory.json<Project>("POST", "/api/projects", { name: "M" });
        const steal = await mallory.json<{ code: string }>("POST", `/api/projects/${malloryProject.id}/saves`, { manifest: manifestOf([{ path: "stolen.txt", data: secret }]) });
        assert.equal(steal.status, 409); // must upload the bytes first (proof of possession)
        const missing = await mallory.json<{ missing: string[] }>("POST", `/api/projects/${malloryProject.id}/blobs/missing`, { hashes: [sha256(secret)] });
        assert.deepEqual(missing.body.missing, [sha256(secret)]); // existence is not revealed
        assert.equal((await mallory.request("GET", `/api/projects/${malloryProject.id}/blobs/${sha256(secret)}`)).statusCode, 404);
        assert.equal((await mallory.request("GET", `/api/projects/${aliceProject.id}/blobs/${sha256(secret)}`)).statusCode, 404);
    });

    test("manifests are validated", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<Project>("POST", "/api/projects", { name: "V" });
        const data = Buffer.from("x");
        await user.putBlob(project.id, data);
        for (const bad of ["../escape.txt", "/abs.txt", "a//b.txt", "a\\b.txt", "./x", "con:txt"]) {
            const response = await user.json("POST", `/api/projects/${project.id}/saves`, { manifest: { format: 1, files: [{ path: bad, hash: sha256(data), size: 1 }] } });
            assert.equal(response.status, 400, bad);
        }
        const wrongSize = await user.json("POST", `/api/projects/${project.id}/saves`, { manifest: { format: 1, files: [{ path: "x.txt", hash: sha256(data), size: 2 }] } });
        assert.equal(wrongSize.status, 400);
        const duplicate = await user.json("POST", `/api/projects/${project.id}/saves`, {
            manifest: { format: 1, files: [{ path: "x.txt", hash: sha256(data), size: 1 }, { path: "x.txt", hash: sha256(data), size: 1 }] },
        });
        assert.equal(duplicate.status, 400);
    });

    test("chunked, resumable upload", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<Project>("POST", "/api/projects", { name: "Big" });
        const data = Buffer.alloc(LIMITS.chunkBytes * 2 + 1234, 7);
        data.write("unique content " + Date.now());
        const hash = sha256(data);
        const begun = await user.json<{ id: string; chunkBytes: number; receivedBytes: number }>("POST", `/api/projects/${project.id}/uploads`, { hash, size: data.length });
        assert.equal(begun.status, 201);
        const chunk = (n: number) => data.subarray(n * LIMITS.chunkBytes, Math.min((n + 1) * LIMITS.chunkBytes, data.length));
        assert.equal((await user.request("PUT", `/api/uploads/${begun.body.id}/chunks/1`, chunk(1), "application/octet-stream")).statusCode, 409); // out of order
        assert.equal((await user.request("PUT", `/api/uploads/${begun.body.id}/chunks/0`, chunk(0), "application/octet-stream")).statusCode, 200);
        assert.equal((await user.request("PUT", `/api/uploads/${begun.body.id}/chunks/0`, chunk(0), "application/octet-stream")).statusCode, 200); // resend
        const status = await user.json<{ receivedBytes: number }>("GET", `/api/uploads/${begun.body.id}`);
        assert.equal(status.body.receivedBytes, LIMITS.chunkBytes); // resume point
        await user.request("PUT", `/api/uploads/${begun.body.id}/chunks/1`, chunk(1), "application/octet-stream");
        await user.request("PUT", `/api/uploads/${begun.body.id}/chunks/2`, chunk(2), "application/octet-stream");
        const done = await user.json<{ hash: string }>("POST", `/api/uploads/${begun.body.id}/complete`);
        assert.equal(done.status, 200);
        assert.equal(done.body.hash, hash);
        const again = await user.json<{ done: boolean }>("POST", `/api/projects/${project.id}/uploads`, { hash, size: data.length });
        assert.deepEqual(again.body, { done: true });
        const other = await Client.register(t.app);
        assert.equal((await other.json("GET", `/api/uploads/${begun.body.id}`)).status, 404);
    });

    test("storage quota", async () => {
        const small = await createTestApp({ storageQuotaBytes: 1000 });
        try {
            const user = await Client.register(small.app);
            const { body: project } = await user.json<Project>("POST", "/api/projects", { name: "Q" });
            const big = Buffer.alloc(1500, 1);
            const response = await user.putBlob(project.id, big);
            assert.equal(response.statusCode, 413);
            assert.equal(JSON.parse(response.body).code, "quota");
        } finally {
            await small.close();
        }
    });

    test("garbage collection removes blobs of deleted projects", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<Project>("POST", "/api/projects", { name: "GC" });
        const data = Buffer.from(`temporary ${Date.now()}`);
        await user.putBlob(project.id, data);
        await user.json("POST", `/api/projects/${project.id}/saves`, { manifest: manifestOf([{ path: "t.txt", data }]) });
        await user.json("DELETE", `/api/projects/${project.id}`);
        const later = new Date(Date.now() + 2 * LIMITS.grantHours * 3_600_000);
        const maintenance = new Maintenance(t.ctx.store, t.files, () => {}, 0, () => later);
        const report = await maintenance.run();
        assert.ok(report.blobs >= 2); // the file and the manifest
        assert.equal(await t.files.has(sha256(data)), false);
    });

    test("a base path prefixes links, redirects, the cookie and editor assets", async () => {
        const sub = await createTestApp({ base: "/verteron" });
        try {
            const login = await sub.app.inject({ method: "GET", url: "/login" });
            assert.match(login.body, /href="\/verteron\/static\/css\/site\.css/);
            assert.match(login.body, /action="\/verteron\/login"/);
            const client = await Client.register(sub.app);
            const { body: project } = await client.json<Project>("POST", "/api/projects", { name: "Sub" });
            const signIn = await new Client(sub.app).form("/login", { email: "nobody@example.com", password: "x".repeat(12), next: "/elsewhere" });
            assert.equal(signIn.statusCode, 401);
            const anonymous = await sub.app.inject({ method: "GET", url: `/editor/${project.id}` });
            assert.equal(anonymous.headers.location, `/verteron/login?next=${encodeURIComponent(`/verteron/editor/${project.id}`)}`);
            const fresh = new Client(sub.app);
            const registered = await fresh.form("/register", { email: "sub@example.com", password: "long enough pw", password2: "long enough pw" });
            assert.equal(registered.headers.location, "/verteron/projects");
            assert.match(String(registered.headers["set-cookie"]), /Path=\/verteron\//);
        } finally {
            await sub.close();
        }
    });

    test("editor page injects the project bootstrap before the engine", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<Project>("POST", "/api/projects", { name: "</script><b>x" });
        const page = await user.request("GET", `/editor/${project.id}`);
        assert.equal(page.statusCode, 200);
        assert.equal(page.headers["cross-origin-embedder-policy"], "require-corp");
        assert.ok(page.body.indexOf("window.verteronProject") < page.body.indexOf("/editor-app/index.js"));
        assert.ok(page.body.includes('href="/editor-app/brand/verteron-icon.svg"'));
        assert.ok(!page.body.includes("</script><b>"), "the project name is escaped inside the script");
        assert.ok(page.body.includes(user.csrf));
        const anonymous = await t.app.inject({ method: "GET", url: `/editor/${project.id}` });
        assert.equal(anonymous.statusCode, 302);
        assert.throws(() => injectEditorPage("<html></html>", {}));
    });
});
