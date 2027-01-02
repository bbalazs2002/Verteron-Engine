// Game code builds through the app service: queueing, coalescing, long-poll, module download, access
// control, and the answer when no compiler service is configured. The compiler is a fake.

import assert from "node:assert/strict";
import { after, before, describe, test } from "node:test";

import type { BuildSource, CompileOutcome, GameCompilerClient } from "../src/services/buildService.js";
import { CompilerBusyError } from "../src/services/buildService.js";
import { Client, createTestApp, type TestApp } from "./helpers.js";

type BuildBody = { id: string; state: string; message: string; log: string; diagnostics: Array<{ file: string; line: number }>; moduleSize: number };

class FakeCompiler implements GameCompilerClient {
    calls: BuildSource[][] = [];
    noCache: boolean[] = [];
    busy = 0;
    private release: (() => void) | null = null;
    hold = false;

    async compile(files: BuildSource[], options: { noCache?: boolean } = {}): Promise<CompileOutcome> {
        if (this.busy > 0) {
            this.busy--;
            throw new CompilerBusyError();
        }
        this.calls.push(files);
        this.noCache.push(options.noCache === true);
        if (this.hold) await new Promise<void>((resolve) => (this.release = resolve));
        const broken = files.some((f) => f.content.includes("broken"));
        return broken
            ? { ok: false, message: "1 error", log: "src/game.cpp:3:1: error: broken", diagnostics: [{ file: "src/game.cpp", line: 3, column: 1, severity: "error", message: "broken" }], module: null }
            : { ok: true, message: "built", log: "", diagnostics: [], module: Buffer.from([0, 0x61, 0x73, 0x6d, 1, 0, 0, 0]) };
    }

    finish(): void {
        this.hold = false;
        this.release?.();
        this.release = null;
    }
}

async function until(client: Client, id: string, state: string): Promise<BuildBody> {
    for (let i = 0; i < 50; i++) {
        const { body } = await client.json<BuildBody>("GET", `/api/builds/${id}`);
        if (body.state === state) return body;
        await new Promise((resolve) => setTimeout(resolve, 10));
    }
    throw new Error(`build ${id} never reached ${state}`);
}

describe("game code builds", () => {
    let t: TestApp;
    const compiler = new FakeCompiler();
    before(async () => {
        t = await createTestApp({}, undefined, compiler);
    });
    after(async () => t.close());

    test("build, poll, download; errors come back as diagnostics", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<{ id: string }>("POST", "/api/projects", { name: "Game" });

        const started = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/game.cpp", content: "int x;" }] });
        assert.equal(started.status, 202);
        const done = await until(user, started.body.id, "succeeded");
        assert.equal(done.moduleSize, 8);
        const module = await user.request("GET", `/api/builds/${started.body.id}/module`);
        assert.equal(module.statusCode, 200);
        assert.equal(module.headers["content-type"], "application/wasm");
        assert.equal(module.rawPayload.length, 8);

        const failed = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/game.cpp", content: "broken" }] });
        const result = await until(user, failed.body.id, "failed");
        assert.equal(result.diagnostics[0]?.line, 3);
        assert.equal((await user.request("GET", `/api/builds/${failed.body.id}/module`)).statusCode, 404);
    });

    test("a burst of requests compiles the newest sources once; long-poll wakes on change", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<{ id: string }>("POST", "/api/projects", { name: "Burst" });
        compiler.hold = true;
        const before = compiler.calls.length;
        const first = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/a.cpp", content: "1" }] });
        await until(user, first.body.id, "running");
        const second = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/a.cpp", content: "2" }] });
        const third = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/a.cpp", content: "3" }] });
        assert.equal(second.body.id, third.body.id); // one waiting build per project
        assert.equal(second.body.state, "queued");

        const poll = user.json<BuildBody>("GET", `/api/builds/${first.body.id}?state=running`);
        compiler.finish();
        assert.equal((await poll).body.state, "succeeded");
        await until(user, third.body.id, "succeeded");
        assert.equal(compiler.calls.length - before, 2);
        assert.equal(compiler.calls.at(-1)?.[0]?.content, "3");
    });

    test("a forced build compiles without the cache, also when it joins a waiting build", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<{ id: string }>("POST", "/api/projects", { name: "Force" });
        const files = [{ path: "src/a.cpp", content: "f" }];
        const plain = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files });
        await until(user, plain.body.id, "succeeded");
        assert.equal(compiler.noCache.at(-1), false);

        compiler.hold = true;
        const running = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files });
        await until(user, running.body.id, "running");
        const forced = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files, force: true });
        const joined = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files });
        assert.equal(forced.body.id, joined.body.id); // a later plain request keeps the waiting build forced
        compiler.finish();
        await until(user, joined.body.id, "succeeded");
        assert.deepEqual(compiler.noCache.slice(-2), [false, true]);
    });

    test("a busy compiler is retried", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<{ id: string }>("POST", "/api/projects", { name: "Busy" });
        compiler.busy = 1;
        const build = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/a.cpp", content: "x" }] });
        // The retry waits busyRetryDelayMs (3 s) in production; here the state just has to leave "queued".
        const body = await until(user, build.body.id, "running");
        assert.equal(body.state, "running");
    });

    test("builds are private and sources are checked", async () => {
        const owner = await Client.register(t.app);
        const other = await Client.register(t.app);
        const { body: project } = await owner.json<{ id: string }>("POST", "/api/projects", { name: "Mine" });
        assert.equal((await other.json("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/a.cpp", content: "" }] })).status, 404);
        const build = await owner.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/a.cpp", content: "" }] });
        assert.equal((await other.json("GET", `/api/builds/${build.body.id}`)).status, 404);
        for (const files of [[], [{ path: "../a.cpp", content: "" }], [{ path: "src/a.txt", content: "" }], "x"]) {
            assert.equal((await owner.json("POST", `/api/projects/${project.id}/builds`, { files })).status, 400, JSON.stringify(files));
        }
    });
});

describe("game code builds without a compiler service", () => {
    let t: TestApp;
    before(async () => {
        t = await createTestApp();
    });
    after(async () => t.close());

    test("answers 'unavailable' with advice", async () => {
        const user = await Client.register(t.app);
        const { body: project } = await user.json<{ id: string }>("POST", "/api/projects", { name: "NoCompiler" });
        const build = await user.json<BuildBody>("POST", `/api/projects/${project.id}/builds`, { files: [{ path: "src/a.cpp", content: "" }] });
        assert.equal(build.body.state, "unavailable");
        assert.match(build.body.message, /SDK/);
    });
});
