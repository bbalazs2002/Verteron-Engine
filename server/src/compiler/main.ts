// The compiler service (Architecture 11.3, image verteron-compiler). It runs on the stack's internal
// network only, has no database access and no secrets but the shared token that the app service sends.
//   POST /compile  {files: [{path, content}], noCache?}  ->  {ok, message, log, diagnostics, module (base64) | null}
//   GET  /healthz                                        ->  {status, version, toolchain}
// One job at a time; a few more wait, the rest get 503 (the app service retries later).

import { createServer, type IncomingMessage, type ServerResponse } from "node:http";
import { timingSafeEqual } from "node:crypto";
import { mkdir } from "node:fs/promises";

import { GameCompiler } from "./compiler.js";
import type { SourceFile } from "./sourcePolicy.js";

function env(name: string, fallback: string): string {
    const value = process.env[name];
    return value === undefined || value === "" ? fallback : value;
}

// The stack's env file is shared with the app service; the compiler needs none of the app's settings, and
// none of them must reach the toolchain (child processes get a minimal environment anyway).
for (const name of Object.keys(process.env)) {
    if (name === "DATABASE_URL" || name.startsWith("AUTH_") || name.startsWith("VERTERON_STORAGE") || name.startsWith("PG")) delete process.env[name];
}

const version = env("VERTERON_VERSION", "0.0.0-dev");
const port = Number.parseInt(env("PORT", "2581"), 10);
const secret = env("COMPILER_SECRET", "");
const maxBodyBytes = 2 * 1024 * 1024;
const maxWaiting = 4;
const cacheBytes = Number.parseInt(env("COMPILER_CACHE_MB", "512"), 10) * 1024 * 1024;

if (secret.length < 32) {
    console.error("COMPILER_SECRET must be set (at least 32 characters)");
    process.exit(1);
}

const settings = {
    emsdkDir: env("EMSDK", "/emsdk"),
    sdkDir: env("VERTERON_SDK_DIR", "/opt/verteron/sdk"),
    workRoot: env("COMPILER_WORK_DIR", "/tmp/verteron-compile"),
    cacheDir: env("COMPILER_CACHE_DIR", "/cache"),
    compileTimeoutMs: Number.parseInt(env("COMPILER_UNIT_TIMEOUT_S", "60"), 10) * 1000,
    linkTimeoutMs: 60_000,
    maxModuleBytes: 8 * 1024 * 1024,
    engineVersion: version,
};
await mkdir(settings.workRoot, { recursive: true });
const compiler = new GameCompiler(settings);
const toolchain = await compiler.init();
await compiler.pruneCache(cacheBytes);

let running: Promise<void> = Promise.resolve();
let waiting = 0;
let jobs = 0;

function authorized(request: IncomingMessage): boolean {
    const header = request.headers["authorization"];
    if (typeof header !== "string" || !header.startsWith("Bearer ")) return false;
    const given = Buffer.from(header.slice("Bearer ".length));
    const expected = Buffer.from(secret);
    return given.length === expected.length && timingSafeEqual(given, expected);
}

function send(response: ServerResponse, status: number, body: unknown): void {
    const text = JSON.stringify(body);
    response.writeHead(status, { "content-type": "application/json", "content-length": Buffer.byteLength(text) });
    response.end(text);
}

function readBody(request: IncomingMessage): Promise<string | null> {
    return new Promise((resolve, reject) => {
        let size = 0;
        const chunks: Buffer[] = [];
        request.on("data", (chunk: Buffer) => {
            size += chunk.length;
            if (size > maxBodyBytes) {
                resolve(null);
                request.destroy();
                return;
            }
            chunks.push(chunk);
        });
        request.on("end", () => resolve(Buffer.concat(chunks).toString("utf8")));
        request.on("error", reject);
    });
}

function parseRequest(text: string): { files: SourceFile[]; noCache: boolean } | null {
    let body: unknown;
    try {
        body = JSON.parse(text);
    } catch {
        return null;
    }
    const files = (body as { files?: unknown }).files;
    if (!Array.isArray(files)) return null;
    const result: SourceFile[] = [];
    for (const item of files) {
        const { path, content } = (item ?? {}) as { path?: unknown; content?: unknown };
        if (typeof path !== "string" || typeof content !== "string") return null;
        result.push({ path, content });
    }
    return { files: result, noCache: (body as { noCache?: unknown }).noCache === true };
}

const server = createServer((request, response) => {
    void (async () => {
        if (request.method === "GET" && request.url === "/healthz") {
            send(response, 200, { status: "ok", version, toolchain, node: process.version, waiting });
            return;
        }
        if (request.method !== "POST" || request.url !== "/compile") {
            send(response, 404, { error: "not found" });
            return;
        }
        if (!authorized(request)) {
            send(response, 401, { error: "unauthorized" });
            return;
        }
        const text = await readBody(request);
        if (text === null) {
            send(response, 413, { error: "request too large" });
            return;
        }
        const parsed = parseRequest(text);
        if (!parsed) {
            send(response, 400, { error: "expected {files: [{path, content}]}" });
            return;
        }
        if (waiting >= maxWaiting) {
            send(response, 503, { error: "the compiler is busy" });
            return;
        }
        waiting++;
        const job = running.then(async () => {
            waiting--;
            const started = Date.now();
            const result = await compiler.compile(parsed.files, { noCache: parsed.noCache });
            jobs++;
            if (jobs % 20 === 0) await compiler.pruneCache(cacheBytes);
            console.log(`compile: ${result.ok ? "ok" : "failed"} in ${Date.now() - started} ms (${result.compiledUnits} compiled, ${result.cachedUnits} cached)`);
            send(response, 200, {
                ok: result.ok,
                message: result.message,
                log: result.log,
                diagnostics: result.diagnostics,
                module: result.module ? result.module.toString("base64") : null,
            });
        });
        running = job.catch((error: unknown) => {
            console.error("compile: internal error", error);
            if (!response.headersSent) send(response, 500, { error: "internal compiler service error" });
        });
    })().catch((error: unknown) => {
        console.error("request failed", error);
        if (!response.headersSent) send(response, 500, { error: "internal error" });
    });
});
server.requestTimeout = 15 * 60_000;
server.listen(port, "0.0.0.0", () => console.log(`verteron-compiler ${version} on port ${port} (${toolchain})`));

for (const signal of ["SIGTERM", "SIGINT"] as const) {
    process.on(signal, () => server.close(() => process.exit(0)));
}
