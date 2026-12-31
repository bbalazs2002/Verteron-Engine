// The PostgreSQL connection pool and safe client checkout. A lost database connection (a restart of the
// database container, a network break) must never end the process: requests fail with an error and the
// pool opens new connections when the database is back.

import pg from "pg";

export function createPool(databaseUrl: string, log: (message: string) => void = () => {}): pg.Pool {
    const pool = new pg.Pool({ connectionString: databaseUrl, max: 10, idleTimeoutMillis: 30_000 });
    // An idle client whose connection breaks is removed by the pool, which then emits 'error': without a
    // listener Node.js treats it as an unhandled error and exits.
    pool.on("error", (error: Error) => {
        log(`database: an idle connection was lost (${error.message}); a new one is opened on the next query`);
    });
    return pool;
}

// Runs `fn` with a checked-out client. The pool watches only its idle clients, so while checked out the
// client gets its own 'error' listener; a client whose connection broke (or that `fail` marks) is destroyed
// on release instead of going back to the pool.
export async function withClient<T>(
    pool: pg.Pool,
    fn: (client: pg.PoolClient, fail: (error: Error) => void) => Promise<T>,
): Promise<T> {
    const client = await pool.connect();
    let broken: Error | undefined;
    const fail = (error: Error) => {
        broken ??= error;
    };
    client.on("error", fail); // stays attached: a destroyed client may still report its end
    try {
        return await fn(client, fail);
    } finally {
        if (!broken) client.off("error", fail);
        client.release(broken);
    }
}

// BEGIN ... COMMIT around `fn`; on an error ROLLBACK, and a client that cannot even roll back is destroyed.
export async function transaction<T>(pool: pg.Pool, fn: (client: pg.PoolClient) => Promise<T>): Promise<T> {
    return withClient(pool, async (client, fail) => {
        await client.query("BEGIN");
        try {
            const result = await fn(client);
            await client.query("COMMIT");
            return result;
        } catch (error) {
            await client.query("ROLLBACK").catch((rollback: unknown) => fail(rollback as Error));
            throw error;
        }
    });
}
