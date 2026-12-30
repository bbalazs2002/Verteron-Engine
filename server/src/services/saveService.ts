// Saves (Architecture 13.3): an immutable snapshot of the project's working copy, stored as a manifest
// blob plus the file blobs it lists. One autosave slot (overwritten), at most N manual saves, one system
// save (before major engine upgrades).

import type { Manifest, ProjectSave, SaveKind } from "../domain.js";
import { LimitError, type Store } from "../repositories/store.js";
import type { BlobService } from "./blobService.js";
import { HttpError, badRequest, notFound } from "./errors.js";
import { LIMITS } from "./limits.js";
import { canonicalManifest, parseManifest } from "./manifest.js";
import type { ProjectService } from "./projectService.js";

export interface SaveRequest {
    manifest: unknown;
    label?: unknown;
}

export class SaveService {
    constructor(
        private readonly store: Store,
        private readonly projects: ProjectService,
        private readonly blobs: BlobService,
        private readonly manualLimit: number,
        private readonly now: () => Date = () => new Date(),
    ) {}

    async list(userId: string, projectId: string): Promise<ProjectSave[]> {
        await this.projects.owned(userId, projectId);
        return this.store.saves.list(projectId);
    }

    async create(userId: string, projectId: string, kind: SaveKind, request: SaveRequest): Promise<ProjectSave> {
        const project = await this.projects.owned(userId, projectId);
        const manifest = parseManifest(request.manifest);
        const label = typeof request.label === "string" ? request.label.trim().slice(0, LIMITS.saveLabelLength) : "";

        // Every file must be stored, provably the user's, and of the declared size.
        const hashes = [...new Set(manifest.files.map((f) => f.hash))];
        const accessible = await this.store.blobs.accessible(userId, hashes, this.now());
        const sizes = await this.store.blobs.sizes(hashes);
        const missing = hashes.filter((h) => !accessible.has(h) || !sizes.has(h));
        if (missing.length > 0) {
            throw new HttpError(409, "Some files have not been uploaded.", "missing_blobs", { missing });
        }
        for (const file of manifest.files) {
            if (sizes.get(file.hash) !== file.size) throw badRequest(`The size of ${file.path} does not match its content.`);
        }

        const { bytes, hash: manifestHash } = canonicalManifest(manifest);
        await this.blobs.putBytes(userId, manifestHash, bytes);

        const user = await this.store.users.byId(userId);
        const totalBytes = manifest.files.reduce((sum, f) => sum + f.size, 0);
        if (user) {
            // Quota: what the user's saves would reference after this save (blobs already counted are free).
            const usage = await this.store.blobs.usageForUser(userId);
            const alreadyCounted = await this.countedBytes(userId, hashes, sizes);
            if (usage + (totalBytes - alreadyCounted) + bytes.length > user.storageQuotaBytes) {
                throw new HttpError(413, "The storage quota of the account is full.", "quota", { usage, quota: user.storageQuotaBytes });
            }
        }

        try {
            const save = await this.store.saves.insert(
                {
                    projectId,
                    kind,
                    label,
                    manifestHash,
                    engineVersion: project.engineVersion,
                    sizeBytes: totalBytes,
                    blobHashes: [manifestHash, ...hashes],
                },
                this.manualLimit,
            );
            await this.store.projects.touch(projectId, this.now());
            return save;
        } catch (error) {
            if (error instanceof LimitError) {
                throw new HttpError(409, error.message, "save_limit", { limit: this.manualLimit });
            }
            throw error;
        }
    }

    // Copies the newest autosave or manual save into the project's system slot (before a breaking engine
    // upgrade). The blobs are already the user's and already counted, so the quota does not change. A
    // project without saves has nothing to keep.
    async keepLatestAsSystem(userId: string, projectId: string, label: string): Promise<ProjectSave | null> {
        const saves = (await this.list(userId, projectId)).filter((s) => s.kind !== "system");
        const latest = saves.reduce<ProjectSave | null>((best, s) => (!best || s.createdAt > best.createdAt ? s : best), null);
        if (!latest) return null;
        const { manifest } = await this.manifest(userId, projectId, latest.id);
        const hashes = [...new Set(manifest.files.map((f) => f.hash))];
        return this.store.saves.insert(
            {
                projectId,
                kind: "system",
                label: label.slice(0, LIMITS.saveLabelLength),
                manifestHash: latest.manifestHash,
                engineVersion: latest.engineVersion,
                sizeBytes: latest.sizeBytes,
                blobHashes: [latest.manifestHash, ...hashes],
            },
            this.manualLimit,
        );
    }

    // Bytes of `hashes` that the user's saves already reference (they do not count again).
    private async countedBytes(userId: string, hashes: string[], sizes: Map<string, number>): Promise<number> {
        let total = 0;
        for (const hash of await this.store.blobs.inUserSaves(userId, hashes)) total += sizes.get(hash) ?? 0;
        return total;
    }

    async manifest(userId: string, projectId: string, saveId: string): Promise<{ save: ProjectSave; manifest: Manifest }> {
        await this.projects.owned(userId, projectId);
        const save = /^[0-9a-f-]{36}$/.test(saveId) ? await this.store.saves.byId(saveId) : null;
        if (!save || save.projectId !== projectId) throw notFound("Save");
        const { stream } = await this.blobs.download(projectId, save.manifestHash);
        const chunks: Buffer[] = [];
        for await (const chunk of stream) chunks.push(chunk as Buffer);
        return { save, manifest: parseManifest(JSON.parse(Buffer.concat(chunks).toString("utf8"))) };
    }

    async delete(userId: string, projectId: string, saveId: string): Promise<void> {
        await this.projects.owned(userId, projectId);
        const save = /^[0-9a-f-]{36}$/.test(saveId) ? await this.store.saves.byId(saveId) : null;
        if (!save || save.projectId !== projectId) throw notFound("Save");
        await this.store.saves.delete(saveId);
    }
}
