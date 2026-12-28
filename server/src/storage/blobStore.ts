// Content-addressed file storage on the blob volume: <root>/objects/ab/cd/<sha256>. Writes go to a temporary
// file in <root>/tmp, are hashed while streaming and renamed into place only if the hash matches, so a
// blob file is either complete and correct or absent. Upload sessions append chunks to <root>/uploads/<id>.

import { createHash, randomUUID } from "node:crypto";
import { createReadStream, createWriteStream } from "node:fs";
import { mkdir, open, rename, rm, stat } from "node:fs/promises";
import path from "node:path";
import type { Readable } from "node:stream";
import { pipeline } from "node:stream/promises";
import { Transform } from "node:stream";

import { HASH_PATTERN } from "../domain.js";

export class BlobIntegrityError extends Error {
    constructor(message: string) {
        super(message);
        this.name = "BlobIntegrityError";
    }
}

export class BlobTooLargeError extends Error {
    constructor(limit: number) {
        super(`more than ${limit} bytes`);
        this.name = "BlobTooLargeError";
    }
}

// Serializes the moments that make a blob appear (commit + database registration) with garbage collection
// (database delete + file delete), so the GC never removes a file that was just stored again. One app
// instance per blob volume (Architecture 13).
export class AsyncMutex {
    private tail: Promise<void> = Promise.resolve();
    run<T>(fn: () => Promise<T>): Promise<T> {
        const result = this.tail.then(fn);
        this.tail = result.then(
            () => undefined,
            () => undefined,
        );
        return result;
    }
}

export type AfterCommit = (size: number) => Promise<void>;

export class BlobStore {
    readonly lock = new AsyncMutex();

    private constructor(private readonly root: string) {}

    static async open(root: string): Promise<BlobStore> {
        await Promise.all(["objects", "tmp", "uploads"].map((d) => mkdir(path.join(root, d), { recursive: true })));
        return new BlobStore(root);
    }

    pathOf(hash: string): string {
        if (!HASH_PATTERN.test(hash)) throw new Error("invalid blob hash");
        return path.join(this.root, "objects", hash.slice(0, 2), hash.slice(2, 4), hash);
    }

    async has(hash: string): Promise<boolean> {
        try {
            await stat(this.pathOf(hash));
            return true;
        } catch {
            return false;
        }
    }

    // Streams `source` into the store; resolves with its size once the SHA-256 equals `hash`. `afterCommit`
    // (database registration) runs under the lock together with the commit.
    async write(hash: string, source: Readable, maxBytes: number, afterCommit?: AfterCommit): Promise<number> {
        const temp = path.join(this.root, "tmp", randomUUID());
        const digest = createHash("sha256");
        let size = 0;
        const meter = new Transform({
            transform(chunk: Buffer, _encoding, callback) {
                size += chunk.length;
                if (size > maxBytes) {
                    callback(new BlobTooLargeError(maxBytes));
                    return;
                }
                digest.update(chunk);
                callback(null, chunk);
            },
        });
        try {
            await pipeline(source, meter, createWriteStream(temp, { flags: "wx" }));
            const actual = digest.digest("hex");
            if (actual !== hash) {
                throw new BlobIntegrityError(`content hash ${actual} does not match ${hash}`);
            }
            await this.lock.run(async () => {
                await this.commit(temp, hash);
                await afterCommit?.(size);
            });
            return size;
        } finally {
            await rm(temp, { force: true });
        }
    }

    read(hash: string): Readable {
        return createReadStream(this.pathOf(hash));
    }

    async size(hash: string): Promise<number> {
        return (await stat(this.pathOf(hash))).size;
    }

    async delete(hash: string): Promise<void> {
        await rm(this.pathOf(hash), { force: true });
    }

    // --- Chunked uploads -------------------------------------------------------------------------

    private uploadPath(id: string): string {
        if (!/^[0-9a-f-]{36}$/.test(id)) throw new Error("invalid upload id");
        return path.join(this.root, "uploads", id);
    }

    async beginUpload(id: string): Promise<void> {
        const handle = await open(this.uploadPath(id), "w");
        await handle.close();
    }

    // Writes one chunk at `offset` (chunks may be resent: the same bytes are written again). Returns the
    // file size afterwards.
    async writeChunk(id: string, offset: number, data: Buffer): Promise<number> {
        const handle = await open(this.uploadPath(id), "r+");
        try {
            await handle.write(data, 0, data.length, offset);
            return (await handle.stat()).size;
        } finally {
            await handle.close();
        }
    }

    // Verifies the assembled upload and moves it into the store.
    async completeUpload(id: string, hash: string, expectedSize: number, afterCommit?: AfterCommit): Promise<void> {
        const file = this.uploadPath(id);
        const info = await stat(file);
        if (info.size !== expectedSize) {
            throw new BlobIntegrityError(`received ${info.size} of ${expectedSize} bytes`);
        }
        const digest = createHash("sha256");
        await pipeline(createReadStream(file), digest);
        const actual = digest.digest("hex");
        if (actual !== hash) {
            throw new BlobIntegrityError(`content hash ${actual} does not match ${hash}`);
        }
        await this.lock.run(async () => {
            await this.commit(file, hash);
            await afterCommit?.(expectedSize);
        });
    }

    async abortUpload(id: string): Promise<void> {
        await rm(this.uploadPath(id), { force: true });
    }

    private async commit(file: string, hash: string): Promise<void> {
        // Always rename over: identical content, and it heals a missing or damaged file.
        const target = this.pathOf(hash);
        await mkdir(path.dirname(target), { recursive: true });
        await rename(file, target);
    }
}
