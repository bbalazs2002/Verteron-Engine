// Blob access for a user: which hashes still have to be uploaded, direct uploads of small files, chunked
// resumable uploads of large ones, and downloads checked against the project's saves.

import { Readable } from "node:stream";

import { HASH_PATTERN, type UploadSession } from "../domain.js";
import type { Store } from "../repositories/store.js";
import { BlobIntegrityError, BlobTooLargeError, type BlobStore } from "../storage/blobStore.js";
import { HttpError, badRequest, notFound } from "./errors.js";
import { LIMITS } from "./limits.js";

export interface UploadStatus {
    id: string;
    chunkBytes: number;
    receivedBytes: number;
    sizeBytes: number;
}

export class BlobService {
    constructor(
        private readonly store: Store,
        private readonly files: BlobStore,
        private readonly now: () => Date = () => new Date(),
    ) {}

    private grantExpiry(): Date {
        return new Date(this.now().getTime() + LIMITS.grantHours * 3_600_000);
    }

    // Hashes the user still has to send. Already stored blobs that the user cannot prove to have count as
    // missing too (the bytes are deduplicated on disk, only the transfer is repeated).
    async missing(userId: string, hashes: unknown): Promise<string[]> {
        if (!Array.isArray(hashes) || hashes.length > LIMITS.manifestFiles + 1) throw badRequest("Expected a list of hashes.");
        const list = [...new Set(hashes.filter((h): h is string => typeof h === "string" && HASH_PATTERN.test(h)))];
        if (list.length !== hashes.length) throw badRequest("Invalid or duplicate hash in the list.");
        const accessible = await this.store.blobs.accessible(userId, list, this.now());
        const existing = await this.store.blobs.existing([...accessible]);
        return list.filter((h) => !existing.has(h));
    }

    private async checkQuota(userId: string, extraBytes: number): Promise<void> {
        const user = await this.store.users.byId(userId);
        if (!user) throw notFound("User");
        const usage = await this.store.blobs.usageForUser(userId);
        if (usage + extraBytes > user.storageQuotaBytes) {
            throw new HttpError(413, "The storage quota of the account is full.", "quota", { usage, quota: user.storageQuotaBytes });
        }
    }

    async putDirect(userId: string, hash: string, body: Readable, declaredBytes: number): Promise<number> {
        if (!HASH_PATTERN.test(hash)) throw badRequest("Invalid hash.");
        if (declaredBytes > LIMITS.directBlobBytes) {
            throw new HttpError(413, `Files above ${LIMITS.directBlobBytes} bytes use a chunked upload.`, "too_large");
        }
        await this.checkQuota(userId, Math.max(declaredBytes, 0));
        try {
            return await this.files.write(hash, body, LIMITS.directBlobBytes, (size) => this.registerFor(userId, hash, size));
        } catch (error) {
            throw mapStorageError(error);
        }
    }

    // Writes server-made content (manifests).
    async putBytes(userId: string, hash: string, bytes: Buffer): Promise<void> {
        await this.files.write(hash, Readable.from([bytes]), bytes.length, (size) => this.registerFor(userId, hash, size));
    }

    private async registerFor(userId: string, hash: string, size: number): Promise<void> {
        await this.store.blobs.register(hash, size);
        await this.store.blobs.grant(userId, [hash], this.grantExpiry());
    }

    async download(projectId: string, hash: string): Promise<{ stream: Readable; size: number }> {
        if (!HASH_PATTERN.test(hash) || !(await this.store.blobs.referencedByProject(projectId, hash))) throw notFound("File");
        try {
            const size = await this.files.size(hash);
            return { stream: this.files.read(hash), size };
        } catch {
            throw notFound("File");
        }
    }

    // --- Chunked uploads ---------------------------------------------------------------------------------

    async beginUpload(userId: string, projectId: string, hash: unknown, size: unknown): Promise<UploadStatus | { done: true }> {
        if (typeof hash !== "string" || !HASH_PATTERN.test(hash)) throw badRequest("Invalid hash.");
        if (typeof size !== "number" || !Number.isSafeInteger(size) || size < 0) throw badRequest("Invalid size.");
        if (size > LIMITS.maxBlobBytes) throw new HttpError(413, `Files are limited to ${LIMITS.maxBlobBytes} bytes.`, "too_large");
        if ((await this.missing(userId, [hash])).length === 0) return { done: true };
        await this.checkQuota(userId, size);
        const upload = await this.store.uploads.create({
            userId,
            projectId,
            expectedHash: hash,
            sizeBytes: size,
            expiresAt: new Date(this.now().getTime() + LIMITS.uploadHours * 3_600_000),
        });
        await this.files.beginUpload(upload.id);
        return status(upload);
    }

    private async ownedUpload(userId: string, uploadId: string): Promise<UploadSession> {
        if (!/^[0-9a-f-]{36}$/.test(uploadId)) throw notFound("Upload");
        const upload = await this.store.uploads.byId(uploadId);
        if (!upload || upload.userId !== userId || upload.expiresAt <= this.now()) throw notFound("Upload");
        return upload;
    }

    async uploadStatus(userId: string, uploadId: string): Promise<UploadStatus> {
        return status(await this.ownedUpload(userId, uploadId));
    }

    // Chunks arrive in order; resending an already received chunk is allowed (retries after a lost answer).
    async putChunk(userId: string, uploadId: string, index: number, data: Buffer): Promise<UploadStatus> {
        const upload = await this.ownedUpload(userId, uploadId);
        const offset = index * LIMITS.chunkBytes;
        if (!Number.isSafeInteger(index) || index < 0 || offset > upload.receivedBytes) {
            throw new HttpError(409, `Expected chunk ${Math.floor(upload.receivedBytes / LIMITS.chunkBytes)}.`, "chunk_order");
        }
        const last = offset + LIMITS.chunkBytes >= upload.sizeBytes;
        const expected = last ? upload.sizeBytes - offset : LIMITS.chunkBytes;
        if (data.length !== expected) throw badRequest(`Chunk ${index} must be ${expected} bytes.`);
        const size = await this.files.writeChunk(upload.id, offset, data);
        upload.receivedBytes = Math.max(upload.receivedBytes, Math.min(size, offset + data.length));
        await this.store.uploads.setReceived(upload.id, upload.receivedBytes);
        return status(upload);
    }

    async completeUpload(userId: string, uploadId: string): Promise<string> {
        const upload = await this.ownedUpload(userId, uploadId);
        try {
            await this.files.completeUpload(upload.id, upload.expectedHash, upload.sizeBytes, (size) =>
                this.registerFor(userId, upload.expectedHash, size),
            );
        } catch (error) {
            if (error instanceof BlobIntegrityError) {
                await this.files.abortUpload(upload.id);
                await this.store.uploads.delete(upload.id);
            }
            throw mapStorageError(error);
        }
        await this.store.uploads.delete(upload.id);
        return upload.expectedHash;
    }

    async abortUpload(userId: string, uploadId: string): Promise<void> {
        const upload = await this.ownedUpload(userId, uploadId);
        await this.files.abortUpload(upload.id);
        await this.store.uploads.delete(upload.id);
    }
}

function status(upload: UploadSession): UploadStatus {
    return { id: upload.id, chunkBytes: LIMITS.chunkBytes, receivedBytes: upload.receivedBytes, sizeBytes: upload.sizeBytes };
}

function mapStorageError(error: unknown): unknown {
    if (error instanceof BlobIntegrityError) return new HttpError(422, error.message, "integrity");
    if (error instanceof BlobTooLargeError) return new HttpError(413, `The file is ${error.message}.`, "too_large");
    return error;
}
