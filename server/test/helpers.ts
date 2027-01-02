// Test fixtures: an app on the in-memory store (or PostgreSQL when VERTERON_TEST_DATABASE_URL is set) with
// a temporary blob directory, and a small client that keeps the session cookie and CSRF token.

import { createHash, randomBytes } from "node:crypto";
import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";

import type { FastifyInstance, LightMyRequestResponse } from "fastify";

import { AccountService } from "../src/auth/accountService.js";
import { SessionService } from "../src/auth/sessionService.js";
import { SignInFlow } from "../src/auth/signInFlow.js";
import { HttpSignInService } from "../src/auth/signInService.js";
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
import { DevAuth, type DevUser } from "./devAuth.js";

export const sha256 = (data: Buffer | string): string => createHash("sha256").update(data).digest("hex");

export interface TestApp {
    app: FastifyInstance;
    ctx: AppContext;
    files: BlobStore;
    auth: DevAuth; // the sign-in service
    advance(ms: number): void; // moves the clock of the sessions and of the sign-in
    dir: string;
    close(): Promise<void>;
}

export async function createTestApp(overrides: Partial<Config> = {}, store: Store = createMemoryStore(), compiler: GameCompilerClient | null = null): Promise<TestApp> {
    const dir = await mkdtemp(path.join(tmpdir(), "verteron-test-"));
    const auth = await DevAuth.start(`http://verteron.test${overrides.base ?? ""}`);
    let offset = 0;
    const now = () => new Date(Date.now() + offset);
    const config = loadConfig({
        auth: auth.config,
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
    const signIn = config.auth ? new HttpSignInService(config.auth, () => {}, now) : null;
    const signInFlow = new SignInFlow(randomBytes(32), now);
    const accounts = new AccountService(store, config.storageQuotaBytes);
    const sessions = new SessionService(store, accounts, signIn, config.sessionDays * 86_400_000, randomBytes(32), now);
    const projects = new ProjectService(store, config.version);
    const blobs = new BlobService(store, files);
    const saves = new SaveService(store, projects, blobs, config.manualSaveLimit);
    const engines = new EngineVersionService(store, projects, saves, [config.version]);
    const builds = new BuildService(projects, compiler);
    const ctx: AppContext = { config, store, signIn, signInFlow, accounts, sessions, projects, saves, engines, blobs, builds, ready: async () => true };
    const app = await buildApp(ctx);
    return {
        app,
        ctx,
        files,
        auth,
        advance: (ms) => {
            offset += ms;
        },
        dir,
        close: async () => {
            builds.stop();
            await app.close();
            await auth.close();
            await store.close();
            await rm(dir, { recursive: true, force: true });
        },
    };
}

// What the prefix-stripping proxy would pass on for an address of this application.
export function localPath(t: TestApp, url: string): string {
    const { pathname, search } = new URL(url, "http://verteron.test");
    return pathname.slice(t.ctx.config.base.length) + search;
}

export class Client {
    csrf = "";
    private readonly cookies = new Map<string, string>();

    constructor(private readonly app: FastifyInstance) {}

    // Somebody new signs in.
    static async signedIn(t: TestApp, user: Partial<DevUser> = {}): Promise<Client> {
        const client = new Client(t.app);
        const response = await client.signIn(t, t.auth.addUser(user));
        if (response.statusCode !== 303) throw new Error(`sign-in failed: ${response.statusCode} ${response.body}`);
        await client.refreshCsrf();
        return client;
    }

    // The whole way: /login, the sign-in service, the callback. Answers the callback's response.
    async signIn(t: TestApp, user: DevUser, next = ""): Promise<LightMyRequestResponse> {
        const start = await this.request("GET", `/login${next ? `?next=${encodeURIComponent(next)}` : ""}`);
        if (start.statusCode !== 303) return start;
        return this.request("GET", localPath(t, t.auth.visit(String(start.headers.location), user)));
    }

    get cookie(): string {
        return [...this.cookies].map(([name, value]) => `${name}=${value}`).join("; ");
    }

    cookieNames(): string[] {
        return [...this.cookies.keys()];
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
            const [, name, value] = /^([^=]+)=([^;]*)/.exec(line)!;
            if (value === "") this.cookies.delete(name!);
            else this.cookies.set(name!, value!);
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
