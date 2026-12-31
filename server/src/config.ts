// Runtime configuration from the environment (Installer contract: PORT, DATABASE_URL; volumes under /data).

import path from "node:path";
import { fileURLToPath } from "node:url";

export type RegistrationMode = "open" | "closed";

export interface Config {
    version: string;
    host: string;
    port: number;
    databaseUrl: string | null; // null: in-memory store (development without a database)
    blobDir: string;
    editorDir: string;           // the built web editor (index.html, index.js, index.wasm, brand/)
    playerDir: string;           // the built player (build/web-release/runtime) that game exports contain
    rootDir: string;             // server package root (views/, public/, migrations/)
    cookieSecure: boolean;
    registration: RegistrationMode;
    sessionDays: number;
    storageQuotaBytes: number;   // default per user
    manualSaveLimit: number;
    trustProxy: boolean;
    // Public path prefix behind a reverse proxy that strips it (BASE_PATH "/verteron/" -> "/verteron"; "" at
    // the root). Routes stay at "/"; links, redirects, the cookie path and asset URLs carry the prefix.
    base: string;
    authRatePerMinute: number;   // sign-in/registration attempts per client IP
    compilerUrl: string | null;  // the compiler service (internal network); null: builds are unavailable
    compilerSecret: string;      // shared token for the compiler service
}

const here = path.dirname(fileURLToPath(import.meta.url));
// dist/src/config.js -> package root
export const packageRoot = path.resolve(here, "..", "..");

function env(name: string, fallback: string): string {
    const value = process.env[name];
    return value === undefined || value === "" ? fallback : value;
}

export function normalizeBase(raw: string): string {
    const trimmed = raw.trim().replace(/\/+$/, "");
    if (trimmed === "") return "";
    if (!/^(\/[A-Za-z0-9._~-]+)+$/.test(trimmed)) throw new Error("BASE_PATH must look like /path/ or /");
    return trimmed;
}

function intEnv(name: string, fallback: number): number {
    const value = Number.parseInt(env(name, String(fallback)), 10);
    if (!Number.isFinite(value)) {
        throw new Error(`${name} must be an integer`);
    }
    return value;
}

export function loadConfig(overrides: Partial<Config> = {}): Config {
    const registration = env("VERTERON_REGISTRATION", "open");
    if (registration !== "open" && registration !== "closed") {
        throw new Error("VERTERON_REGISTRATION must be 'open' or 'closed'");
    }
    const config: Config = {
        version: env("VERTERON_VERSION", "0.6.0"),
        host: env("HOST", "0.0.0.0"),
        port: intEnv("PORT", 2580),
        databaseUrl: process.env["DATABASE_URL"] ? String(process.env["DATABASE_URL"]) : null,
        blobDir: env("VERTERON_BLOB_DIR", "/data/blobs"),
        editorDir: env("VERTERON_EDITOR_DIR", path.join(packageRoot, "editor")),
        playerDir: env("VERTERON_PLAYER_DIR", path.join(packageRoot, "player")),
        rootDir: packageRoot,
        cookieSecure: env("VERTERON_COOKIE_SECURE", "true") !== "false",
        registration,
        sessionDays: intEnv("VERTERON_SESSION_DAYS", 30),
        storageQuotaBytes: intEnv("VERTERON_STORAGE_QUOTA_MB", 1024) * 1024 * 1024,
        manualSaveLimit: intEnv("VERTERON_MANUAL_SAVES", 5),
        trustProxy: env("VERTERON_TRUST_PROXY", "true") !== "false",
        base: normalizeBase(env("BASE_PATH", "/")),
        authRatePerMinute: intEnv("VERTERON_AUTH_RATE", 10),
        compilerUrl: process.env["COMPILER_URL"] ? String(process.env["COMPILER_URL"]) : null,
        compilerSecret: env("COMPILER_SECRET", ""),
    };
    if (config.compilerUrl !== null && config.compilerSecret.length < 32) {
        throw new Error("COMPILER_SECRET must have at least 32 characters when COMPILER_URL is set");
    }
    return { ...config, ...overrides };
}
