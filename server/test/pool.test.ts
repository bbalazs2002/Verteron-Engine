// A lost database connection must not end the process (db/pool.ts): the pool's idle clients and checked-out
// clients both have an 'error' listener, and a broken client is destroyed instead of being reused.

import assert from "node:assert/strict";
import { EventEmitter } from "node:events";
import { describe, test } from "node:test";

import type pg from "pg";

import { createPool, transaction, withClient } from "../src/db/pool.js";

// A checked-out client: queries succeed unless their text is in `failing`; release() is recorded.
class FakeClient extends EventEmitter {
    released: Array<Error | boolean | undefined> = [];
    queries: string[] = [];
    constructor(private readonly failing: Set<string> = new Set()) {
        super();
    }
    async query(text: string): Promise<{ rows: never[] }> {
        this.queries.push(text);
        if (this.failing.has(text)) throw new Error(`${text} failed: connection terminated`);
        return { rows: [] };
    }
    release(error?: Error | boolean): void {
        this.released.push(error);
    }
}

const poolOf = (client: FakeClient) => ({ connect: async () => client }) as unknown as pg.Pool;

describe("database pool", () => {
    test("an idle connection error is logged, not thrown", async () => {
        const logged: string[] = [];
        const pool = createPool("postgresql://verteron:x@127.0.0.1:9/verteron", (message) => logged.push(message));
        assert.doesNotThrow(() => pool.emit("error", new Error("terminating connection due to administrator command")));
        assert.match(logged[0] ?? "", /idle connection was lost \(terminating connection/);
        await pool.end();
    });

    test("a connection lost while checked out is caught and the client is destroyed", async () => {
        const client = new FakeClient();
        const result = await withClient(poolOf(client), async () => {
            assert.doesNotThrow(() => client.emit("error", new Error("Connection terminated unexpectedly")));
            return 42;
        });
        assert.equal(result, 42);
        assert.equal(client.released.length, 1);
        assert.match(String(client.released[0]), /Connection terminated unexpectedly/);
        assert.doesNotThrow(() => client.emit("error", new Error("late report"))); // still listened to
    });

    test("a healthy client goes back to the pool without a listener left behind", async () => {
        const client = new FakeClient();
        await withClient(poolOf(client), async () => {});
        assert.deepEqual(client.released, [undefined]);
        assert.equal(client.listenerCount("error"), 0);
    });

    test("a transaction rolls back on an error; a failed rollback destroys the client", async () => {
        const ok = new FakeClient();
        await assert.rejects(
            transaction(poolOf(ok), async () => {
                throw new Error("limit");
            }),
            /limit/,
        );
        assert.deepEqual(ok.queries, ["BEGIN", "ROLLBACK"]);
        assert.deepEqual(ok.released, [undefined]);

        const dead = new FakeClient(new Set(["ROLLBACK"]));
        await assert.rejects(
            transaction(poolOf(dead), async () => {
                throw new Error("lost");
            }),
            /lost/, // the original error, not the rollback's
        );
        assert.match(String(dead.released[0]), /ROLLBACK failed/);

        const committed = new FakeClient();
        assert.equal(await transaction(poolOf(committed), async () => "done"), "done");
        assert.deepEqual(committed.queries, ["BEGIN", "COMMIT"]);
    });
});
