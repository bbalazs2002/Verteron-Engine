// Repository contract tests (Liskov): the memory and PostgreSQL stores behave the same.

import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { after, before, describe, test } from "node:test";

import pg from "pg";

import { migrate, readMigrationList } from "../src/db/migrate.js";
import { createMemoryStore } from "../src/repositories/memory.js";
import { createPostgresStore } from "../src/repositories/postgres.js";
import { ConflictError, LimitError, type Store } from "../src/repositories/store.js";
import { sha256 } from "./helpers.js";

const h = (text: string) => sha256(text);

function contract(name: string, makeStore: () => Promise<Store>, cleanup: () => Promise<void> = async () => {}) {
    describe(`${name} store`, () => {
        let store: Store;
        before(async () => {
            store = await makeStore();
        });
        after(async () => {
            await cleanup();
        });

        test("two users may share an address, and a user's projects go with them", async () => {
            const user = await store.users.create(`a-${Date.now()}@x.io`, 1000);
            const twin = await store.users.create(user.email, 1000, { name: "Twin", emailVerified: true });
            assert.notEqual(twin.id, user.id);
            assert.deepEqual([user.name, user.emailVerified, twin.name, twin.emailVerified], ["", false, "Twin", true]);
            await store.users.updateProfile(twin.id, { email: "new@x.io", name: "New", emailVerified: false });
            assert.deepEqual(await store.users.byId(twin.id), { ...twin, email: "new@x.io", name: "New", emailVerified: false });
            const project = await store.projects.create(user.id, "P", "0.1.0");
            await store.users.delete(user.id);
            assert.equal(await store.projects.byId(project.id), null);
        });

        test("one autosave slot, a manual limit and blob accounting", async () => {
            const user = await store.users.create(`b-${Date.now()}@x.io`, 10_000);
            const other = await store.users.create(`c-${Date.now()}@x.io`, 10_000);
            const project = await store.projects.create(user.id, "P", "0.1.0");
            const blobs = [h("m1"), h("f1"), h("f2")];
            for (const blob of blobs) await store.blobs.register(blob, 100);
            const base = { projectId: project.id, label: "", engineVersion: "0.1.0", sizeBytes: 200, manifestHash: blobs[0]! };
            const a1 = await store.saves.insert({ ...base, kind: "autosave", blobHashes: blobs }, 2);
            const a2 = await store.saves.insert({ ...base, kind: "autosave", blobHashes: blobs.slice(0, 2) }, 2);
            const list = await store.saves.list(project.id);
            assert.equal(list.length, 1);
            assert.equal(list[0]!.id, a2.id);
            assert.notEqual(a1.id, a2.id);
            await store.saves.insert({ ...base, kind: "manual", blobHashes: blobs }, 2);
            await store.saves.insert({ ...base, kind: "manual", blobHashes: blobs }, 2);
            await assert.rejects(store.saves.insert({ ...base, kind: "manual", blobHashes: blobs }, 2), LimitError);
            assert.equal(await store.blobs.usageForUser(user.id), 300); // distinct blobs
            assert.deepEqual([...(await store.blobs.inUserSaves(user.id, [blobs[2]!, h("zz")]))], [blobs[2]]);
            assert.equal((await store.blobs.accessible(other.id, blobs, new Date())).size, 0);
            await store.blobs.grant(other.id, [blobs[1]!], new Date(Date.now() + 60_000));
            assert.deepEqual([...(await store.blobs.accessible(other.id, blobs, new Date()))], [blobs[1]]);
            assert.equal(await store.blobs.referencedByProject(project.id, blobs[2]!), true);
        });

        test("garbage: unreferenced, ungranted and old blobs only", async () => {
            const user = await store.users.create(`d-${Date.now()}@x.io`, 10_000);
            const orphan = h(`orphan-${Date.now()}`);
            const granted = h(`granted-${Date.now()}`);
            await store.blobs.register(orphan, 5);
            await store.blobs.register(granted, 5);
            await store.blobs.grant(user.id, [granted], new Date(Date.now() + 60_000));
            const future = new Date(Date.now() + 1000);
            const garbage = await store.blobs.unreferenced(future, 10_000);
            assert.ok(garbage.includes(orphan));
            assert.ok(!garbage.includes(granted));
            assert.equal((await store.blobs.unreferenced(new Date(0), 10)).includes(orphan), false); // too young
            assert.ok((await store.blobs.deleteExpiredGrants(new Date(Date.now() + 120_000))) >= 1);
            assert.ok((await store.blobs.unreferenced(future, 10_000)).includes(granted));
            await store.blobs.delete([orphan, granted]);
            assert.equal((await store.blobs.existing([orphan])).size, 0);
        });

        test("identities are unique per provider and listed by it", async () => {
            const user = await store.users.create(`f-${Date.now()}@x.io`, 1);
            const subject = `id-${Date.now()}`;
            const provider = `p-${Date.now()}`;
            assert.equal(await store.identities.anyOf(provider), false);
            await store.identities.create(user.id, provider, subject, null);
            await assert.rejects(store.identities.create(user.id, provider, subject, null), ConflictError);
            assert.equal(await store.identities.anyOf(provider), true);
            assert.deepEqual((await store.identities.listByProvider(provider)).map((i) => [i.userId, i.subject]), [[user.id, subject]]);
        });

        test("merging moves the projects, keeps the larger quota and removes the old user", async () => {
            const from = await store.users.create("old@x.io", 5000);
            const into = await store.users.create("new@x.io", 1000);
            const project = await store.projects.create(from.id, "P", "0.1.0");
            const kept = await store.projects.create(into.id, "Q", "0.1.0");
            await store.identities.create(from.id, "password", `old-${Date.now()}@x.io`, "hash");
            const upload = await store.uploads.create({ userId: from.id, projectId: project.id, expectedHash: h("u"), sizeBytes: 1, expiresAt: new Date(Date.now() + 60_000) });
            await store.users.merge(from.id, into.id);
            assert.equal(await store.users.byId(from.id), null);
            assert.deepEqual((await store.projects.listByOwner(into.id)).map((p) => p.id).sort(), [project.id, kept.id].sort());
            assert.equal((await store.users.byId(into.id))?.storageQuotaBytes, 5000);
            assert.equal((await store.uploads.byId(upload.id))?.userId, into.id);
            await assert.rejects(store.users.merge(from.id, into.id));
            await assert.rejects(store.users.merge(into.id, into.id));
            assert.ok(await store.projects.byId(kept.id), "a refused merge changes nothing");
        });

        test("sessions keep the sign-in service's answer and expire", async () => {
            const user = await store.users.create(`e-${Date.now()}@x.io`, 1);
            const at = new Date(Date.now() - 5000);
            const session = (name: string, expiresAt: Date) =>
                store.sessions.create({ userId: user.id, tokenHash: h(`${name}${Date.now()}`), expiresAt, authSid: name, checkedAt: at, checkAfterSeconds: 60 });
            const s1 = await session("s1", new Date(Date.now() - 1000));
            const s2 = await session("s2", new Date(Date.now() + 60_000));
            assert.ok((await store.sessions.deleteExpired(new Date())) >= 1);
            assert.equal(await store.sessions.byTokenHash(s1.tokenHash), null);
            assert.deepEqual(await store.sessions.byTokenHash(s2.tokenHash), s2);
            const later = new Date();
            await store.sessions.checked(s2.id, later, 30);
            assert.deepEqual(await store.sessions.byTokenHash(s2.tokenHash), { ...s2, checkedAt: later, checkAfterSeconds: 30 });
        });
    });
}

contract("memory", async () => createMemoryStore());

const MIGRATIONS = new URL("../../migrations", import.meta.url).pathname;

// A database from before the central sign-in: accounts and projects stay, sessions end.
async function upgradeKeepsOldAccounts(pool: pg.Pool): Promise<void> {
    const [first, ...rest] = await readMigrationList(MIGRATIONS);
    await pool.query(await readFile(`${MIGRATIONS}/${first}`, "utf8"));
    await pool.query("CREATE TABLE schema_migrations (name text PRIMARY KEY, applied_at timestamptz NOT NULL DEFAULT now())");
    await pool.query("INSERT INTO schema_migrations (name) VALUES ($1)", [first]);
    const id = "00000000-0000-4000-8000-000000000001";
    await pool.query("INSERT INTO users (id, email, storage_quota_bytes) VALUES ($1, 'before@x.io', 7)", [id]);
    await pool.query("INSERT INTO user_identities (id, user_id, provider, subject, secret_hash) VALUES ($1, $1, 'password', 'before@x.io', 'hash')", [id]);
    await pool.query("INSERT INTO sessions (id, user_id, token_hash, expires_at) VALUES ($1, $1, 'hash', now() + interval '1 day')", [id]);
    await pool.query("INSERT INTO projects (id, owner_id, name, engine_version) VALUES ($1, $1, 'Old', '0.1.0')", [id]);
    assert.deepEqual(await migrate(pool, MIGRATIONS), rest);
    const store = createPostgresStore(pool);
    assert.deepEqual(await store.users.byId(id).then((u) => [u?.email, u?.name, u?.emailVerified, u?.storageQuotaBytes]), ["before@x.io", "", false, 7]);
    assert.equal((await store.identities.find("password", "before@x.io"))?.secretHash, "hash");
    assert.equal((await store.projects.listByOwner(id)).length, 1);
    assert.equal(await store.sessions.byTokenHash("hash"), null);
}

const databaseUrl = process.env["VERTERON_TEST_DATABASE_URL"];
if (databaseUrl) {
    let pool: pg.Pool;
    contract(
        "postgres",
        async () => {
            pool = new pg.Pool({ connectionString: databaseUrl, max: 4 });
            await pool.query("DROP SCHEMA public CASCADE; CREATE SCHEMA public;");
            await upgradeKeepsOldAccounts(pool);
            assert.deepEqual(await migrate(pool, new URL("../../migrations", import.meta.url).pathname), []); // idempotent
            return createPostgresStore(pool);
        },
        async () => {
            await pool.end();
        },
    );
} else {
    test("postgres store (skipped: VERTERON_TEST_DATABASE_URL is not set)", { skip: true }, () => {});
}
