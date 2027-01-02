// Entry point: configuration, database migrations, storage, services, HTTP server, maintenance timer,
// graceful shutdown (SIGTERM from docker stop).

import { randomBytes } from "node:crypto";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import path from "node:path";

import { AccountService } from "./auth/accountService.js";
import { SessionService } from "./auth/sessionService.js";
import { SignInFlow } from "./auth/signInFlow.js";
import { HttpSignInService } from "./auth/signInService.js";
import { loadConfig, type Config } from "./config.js";
import { migrate } from "./db/migrate.js";
import { buildApp } from "./http/app.js";
import type { AppContext } from "./http/context.js";
import { createMemoryStore } from "./repositories/memory.js";
import { createPool, createPostgresStore } from "./repositories/postgres.js";
import type { Store } from "./repositories/store.js";
import { BlobService } from "./services/blobService.js";
import { BuildService } from "./services/buildService.js";
import { HttpCompilerClient } from "./services/compilerClient.js";
import { Maintenance } from "./services/maintenance.js";
import { ProjectService } from "./services/projectService.js";
import { EngineVersionService } from "./services/engineVersionService.js";
import { SaveService } from "./services/saveService.js";
import { BlobStore } from "./storage/blobStore.js";

// A persistent random key on the data volume (CSRF tokens and started sign-ins survive restarts).
async function secretKey(dir: string, name: string): Promise<Buffer> {
    const file = path.join(dir, ".keys", name);
    try {
        const key = Buffer.from((await readFile(file, "utf8")).trim(), "base64");
        if (key.length >= 32) return key;
    } catch {
        // created below
    }
    const key = randomBytes(32);
    await mkdir(path.dirname(file), { recursive: true, mode: 0o700 });
    await writeFile(file, key.toString("base64"), { mode: 0o600 });
    return key;
}

export async function createContext(config: Config, log: (m: string) => void): Promise<{ ctx: AppContext; files: BlobStore }> {
    let store: Store;
    let ready: () => Promise<boolean>;
    if (config.databaseUrl) {
        const pool = createPool(config.databaseUrl, log);
        await migrate(pool, path.join(config.rootDir, "migrations"), log);
        store = createPostgresStore(pool);
        ready = async () => {
            try {
                await pool.query("SELECT 1");
                return true;
            } catch {
                return false;
            }
        };
    } else {
        log("DATABASE_URL is not set: using the in-memory store (data is lost on restart)");
        store = createMemoryStore();
        ready = async () => true;
    }
    const files = await BlobStore.open(config.blobDir);
    const key = await secretKey(config.blobDir, "csrf");
    const signIn = config.auth ? new HttpSignInService(config.auth, log) : null;
    const signInFlow = new SignInFlow(key);
    const accounts = new AccountService(store, config.storageQuotaBytes);
    const sessions = new SessionService(store, accounts, signIn, config.sessionDays * 86_400_000, key);
    const projects = new ProjectService(store, config.version);
    const blobs = new BlobService(store, files);
    const saves = new SaveService(store, projects, blobs, config.manualSaveLimit);
    const engines = new EngineVersionService(store, projects, saves, [config.version]); // one hosted engine build
    const compiler = config.compilerUrl ? new HttpCompilerClient(config.compilerUrl, config.compilerSecret) : null;
    const builds = new BuildService(projects, compiler);
    log(compiler ? `game code builds through ${config.compilerUrl}` : "no compiler service (COMPILER_URL): game code builds are unavailable");
    log(config.auth ? `sign-in through ${config.auth.publicUrl}` : "no sign-in service (AUTH_*): nobody can sign in");
    return { ctx: { config, store, signIn, signInFlow, accounts, sessions, projects, saves, engines, blobs, builds, ready }, files };
}

async function main(): Promise<void> {
    const config = loadConfig();
    const log = (message: string) => console.log(`[verteron] ${message}`);
    const { ctx, files } = await createContext(config, log);
    const app = await buildApp(ctx, { logger: true });
    const maintenance = new Maintenance(ctx.store, files, log);
    maintenance.start(15 * 60 * 1000);

    let stopping = false;
    const stop = async (signal: string) => {
        if (stopping) return;
        stopping = true;
        log(`${signal}: shutting down`);
        maintenance.stop();
        ctx.builds.stop();
        await app.close();
        await ctx.store.close();
        process.exit(0);
    };
    process.on("SIGTERM", () => void stop("SIGTERM"));
    process.on("SIGINT", () => void stop("SIGINT"));

    await app.listen({ host: config.host, port: config.port });
    log(`version ${config.version} listening on ${config.host}:${config.port}`);
}

if (process.argv[1] && import.meta.url === new URL(`file://${process.argv[1]}`).href) {
    main().catch((error: unknown) => {
        console.error(error);
        process.exit(1);
    });
}
