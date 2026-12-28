// Repository contract tests (Liskov): the memory and PostgreSQL stores behave the same.

import assert from "node:assert/strict";
import { after, before, describe, test } from "node:test";

import pg from "pg";

import { migrate } from "../src/db/migrate.js";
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

        test("users are unique by email (case-insensitive) and cascade on delete", async () => {
            const user = await store.users.create(`a-${Date.now()}@x.io`, 1000);
            await assert.rejects(store.users.create(user.email, 1000), ConflictError);
            assert.equal((await store.users.byEmail(user.email.toUpperCase()))?.id, user.id);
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

        test("sessions expire and can be revoked per user", async () => {
            const user = await store.users.create(`e-${Date.now()}@x.io`, 1);
            const s1 = await store.sessions.create(user.id, h(`t1${Date.now()}`), new Date(Date.now() - 1000));
            const s2 = await store.sessions.create(user.id, h(`t2${Date.now()}`), new Date(Date.now() + 60_000));
            assert.ok((await store.sessions.deleteExpired(new Date())) >= 1);
            assert.equal(await store.sessions.byTokenHash(s1.tokenHash), null);
            const s3 = await store.sessions.create(user.id, h(`t3${Date.now()}`), new Date(Date.now() + 60_000));
            await store.sessions.deleteForUser(user.id, s3.id);
            assert.equal(await store.sessions.byTokenHash(s2.tokenHash), null);
            assert.notEqual(await store.sessions.byTokenHash(s3.tokenHash), null);
        });
    });
}

contract("memory", async () => createMemoryStore());

const databaseUrl = process.env["VERTERON_TEST_DATABASE_URL"];
if (databaseUrl) {
    let pool: pg.Pool;
    contract(
        "postgres",
        async () => {
            pool = new pg.Pool({ connectionString: databaseUrl, max: 4 });
            await pool.query("DROP SCHEMA public CASCADE; CREATE SCHEMA public;");
            await migrate(pool, new URL("../../migrations", import.meta.url).pathname);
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
