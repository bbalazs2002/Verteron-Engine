// Test fixtures: an app on the in-memory store (or PostgreSQL when VERTERON_TEST_DATABASE_URL is set) with
// a temporary blob directory, and a small client that keeps the session cookie and CSRF token.

import { createHash, randomBytes } from "node:crypto";
import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";

import type { FastifyInstance, LightMyRequestResponse } from "fastify";

import { AuthProviderRegistry } from "../src/auth/authProvider.js";
import { PasswordAuthProvider } from "../src/auth/passwordProvider.js";
import { SessionService } from "../src/auth/sessionService.js";
import { loadConfig, type Config } from "../src/config.js";
import { buildApp } from "../src/http/app.js";
import type { AppContext } from "../src/http/context.js";
import { createMemoryStore } from "../src/repositories/memory.js";
import type { Store } from "../src/repositories/store.js";
import { BlobService } from "../src/services/blobService.js";
import { ProjectService } from "../src/services/projectService.js";
import { BuildService, type GameCompilerClient } from "../src/services/buildService.js";
import { EngineVersionService } from "../src/services/engineVersionService.js";
import { SaveService } from "../src/services/saveService.js";
import { BlobStore } from "../src/storage/blobStore.js";

export const sha256 = (data: Buffer | string): string => createHash("sha256").update(data).digest("hex");

export interface TestApp {
    app: FastifyInstance;
    ctx: AppContext;
    files: BlobStore;
    dir: string;
    close(): Promise<void>;
}

export async function createTestApp(overrides: Partial<Config> = {}, store: Store = createMemoryStore(), compiler: GameCompilerClient | null = null): Promise<TestApp> {
    const dir = await mkdtemp(path.join(tmpdir(), "verteron-test-"));
    const config = loadConfig({
        databaseUrl: null,
        blobDir: path.join(dir, "blobs"),
        editorDir: path.join(dir, "editor"),
        playerDir: path.join(dir, "player"),
        cookieSecure: false,
        version: "0.1.0-test",
        authRatePerMinute: 10_000,
        ...overrides,
    });
    const files = await BlobStore.open(config.blobDir);
    const auth = new AuthProviderRegistry();
    const password = new PasswordAuthProvider(store, {
        registrationOpen: () => config.registration === "open",
        storageQuotaBytes: config.storageQuotaBytes,
    });
    auth.add(password);
    const sessions = new SessionService(store, config.sessionDays * 86_400_000, randomBytes(32));
    const projects = new ProjectService(store, config.version);
    const blobs = new BlobService(store, files);
    const saves = new SaveService(store, projects, blobs, config.manualSaveLimit);
    const engines = new EngineVersionService(store, projects, saves, [config.version]);
    const builds = new BuildService(projects, compiler);
    const ctx: AppContext = { config, store, auth, password, sessions, projects, saves, engines, blobs, builds, ready: async () => true };
    const app = await buildApp(ctx);
    return {
        app,
        ctx,
        files,
        dir,
        close: async () => {
            builds.stop();
            await app.close();
            await store.close();
            await rm(dir, { recursive: true, force: true });
        },
    };
}

export class Client {
    cookie = "";
    csrf = "";

    constructor(private readonly app: FastifyInstance) {}

    static async register(app: FastifyInstance, email = `user${randomBytes(4).toString("hex")}@example.com`): Promise<Client> {
        const client = new Client(app);
        const response = await client.form("/register", { email, password: "correct horse battery", password2: "correct horse battery" });
        if (response.statusCode !== 303) throw new Error(`registration failed: ${response.statusCode} ${response.body}`);
        await client.refreshCsrf();
        return client;
    }

    // Reads the CSRF token from the projects page (as a browser would).
    async refreshCsrf(): Promise<void> {
        const page = await this.request("GET", "/projects");
        const match = /name="_csrf" value="([^"]+)"/.exec(page.body);
        if (!match) throw new Error("no CSRF token on the page");
        this.csrf = match[1]!;
    }

    async form(url: string, fields: Record<string, string>): Promise<LightMyRequestResponse> {
        return this.request("POST", url, new URLSearchParams(fields).toString(), "application/x-www-form-urlencoded");
    }

    async request(method: string, url: string, body?: string | Buffer, type?: string, extra: Record<string, string> = {}): Promise<LightMyRequestResponse> {
        const headers: Record<string, string> = { host: "verteron.test", ...extra };
        if (this.cookie) headers["cookie"] = this.cookie;
        if (type) headers["content-type"] = type;
        if (this.csrf && method !== "GET") headers["x-csrf-token"] = headers["x-csrf-token"] ?? this.csrf;
        const response = await this.app.inject({ method: method as "GET", url, headers, payload: body });
        const set = response.headers["set-cookie"];
        for (const line of Array.isArray(set) ? set : set ? [set] : []) {
            const pair = line.split(";")[0]!;
            if (pair.startsWith("vt_session=")) this.cookie = pair.endsWith("=") ? "" : pair;
        }
        return response;
    }

    async json<T = unknown>(method: string, url: string, body?: unknown): Promise<{ status: number; body: T }> {
        const response = await this.request(method, url, body === undefined ? undefined : JSON.stringify(body), body === undefined ? undefined : "application/json");
        return { status: response.statusCode, body: (response.body ? JSON.parse(response.body) : null) as T };
    }

    async putBlob(projectId: string, data: Buffer, hash = sha256(data)): Promise<LightMyRequestResponse> {
        return this.request("PUT", `/api/projects/${projectId}/blobs/${hash}`, data, "application/octet-stream");
    }
}
