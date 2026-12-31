// Applies the SQL migrations listed in migrations/migrations.txt (the Installer reads the same list to know
// whether a release changed the schema). Each migration runs once, in its own transaction; an advisory lock
// keeps two starting containers from migrating at the same time.

import { readFile } from "node:fs/promises";
import path from "node:path";

import type pg from "pg";

import { withClient } from "./pool.js";

const LOCK_KEY = 0x5645525445524f4e; // "VERTERON" (fits a bigint)

export async function readMigrationList(dir: string): Promise<string[]> {
    const text = await readFile(path.join(dir, "migrations.txt"), "utf8");
    return text
        .split(/\r?\n/)
        .map((line) => line.trim())
        .filter((line) => line.length > 0);
}

export async function migrate(pool: pg.Pool, dir: string, log: (message: string) => void = () => {}): Promise<string[]> {
    const names = await readMigrationList(dir);
    const applied: string[] = [];
    await withClient(pool, async (client, fail) => {
        try {
            await client.query("SELECT pg_advisory_lock($1)", [LOCK_KEY]);
            await client.query(
                "CREATE TABLE IF NOT EXISTS schema_migrations (name text PRIMARY KEY, applied_at timestamptz NOT NULL DEFAULT now())",
            );
            const done = new Set((await client.query<{ name: string }>("SELECT name FROM schema_migrations")).rows.map((r) => r.name));
            for (const name of names) {
                if (done.has(name)) continue;
                const sql = await readFile(path.join(dir, name), "utf8");
                await client.query("BEGIN");
                try {
                    await client.query(sql);
                    await client.query("INSERT INTO schema_migrations (name) VALUES ($1)", [name]);
                    await client.query("COMMIT");
                } catch (error) {
                    await client.query("ROLLBACK").catch((rollback: unknown) => fail(rollback as Error));
                    throw new Error(`migration ${name} failed: ${(error as Error).message}`);
                }
                applied.push(name);
                log(`migration applied: ${name}`);
            }
        } finally {
            // A broken connection releases the lock with the session; the client is then destroyed.
            await client.query("SELECT pg_advisory_unlock($1)", [LOCK_KEY]).catch((error: unknown) => fail(error as Error));
        }
    });
    return applied;
}
