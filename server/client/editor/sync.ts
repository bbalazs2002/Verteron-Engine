// Saves and the server: loading the latest save into the working copy, saving it (upload what the server
// lacks, then the manifest), restoring, deleting, and blob uploads (direct for small files, chunked and
// resumable for large ones).

import { Api, ApiError } from "./api.js";
import type { Bootstrap, Emit, Manifest, SaveJson } from "./types.js";
import { WorkingCopy } from "./workingCopy.js";

const PARALLEL = 4;

async function parallel<T>(items: T[], limit: number, run: (item: T) => Promise<void>): Promise<void> {
    let next = 0;
    const workers = Array.from({ length: Math.min(limit, items.length) }, async () => {
        while (next < items.length) {
            const item = items[next++]!;
            await run(item);
        }
    });
    await Promise.all(workers);
}

// Uploads one blob of a project (`projectPath`: "/projects/<id>"); large ones in resumable chunks. `onProgress`
// gets the bytes sent so far. Shared by the editor's saves and the Projects page's import.
export async function uploadBlob(
    api: Api,
    projectPath: string,
    limits: { directBlobBytes: number },
    hash: string,
    data: Uint8Array,
    onProgress?: (loaded: number) => void,
): Promise<void> {
    if (data.length <= limits.directBlobBytes) {
        await api.putBytes(`${projectPath}/blobs/${hash}`, data, onProgress);
        onProgress?.(data.length);
        return;
    }
    type Status = { id: string; chunkBytes: number; receivedBytes: number; sizeBytes: number };
    const begun = await api.json<Status | { done: true }>("POST", `${projectPath}/uploads`, { hash, size: data.length });
    if ("done" in begun) {
        onProgress?.(data.length);
        return;
    }
    let status: Status = begun;
    let failures = 0;
    while (status.receivedBytes < data.length) {
        const index = Math.floor(status.receivedBytes / status.chunkBytes);
        const start = index * status.chunkBytes;
        const chunk = data.subarray(start, Math.min(start + status.chunkBytes, data.length));
        try {
            status = await api.putBytes<Status>(`/uploads/${status.id}/chunks/${index}`, chunk, (loaded) => onProgress?.(start + loaded));
            failures = 0;
        } catch (error) {
            // Resume after a network hiccup from what the server has (a few tries, growing pauses).
            if (!(error instanceof ApiError) || error.status !== 0 || ++failures > 5) throw error;
            await new Promise((r) => setTimeout(r, 1000 * failures));
            status = await api.json<Status>("GET", `/uploads/${status.id}`);
        }
    }
    await api.json("POST", `/uploads/${status.id}/complete`);
    onProgress?.(data.length);
}

export function displayTime(iso: string): string {
    const date = new Date(iso);
    return Number.isNaN(date.getTime()) ? iso : date.toLocaleString(undefined, { dateStyle: "short", timeStyle: "short" });
}

export function saveEvent(save: SaveJson): Record<string, unknown> {
    return { ...save, createdText: displayTime(save.createdAt) };
}

export class ProjectSync {
    private readonly projectPath: string;

    constructor(
        private readonly api: Api,
        private readonly boot: Bootstrap,
        private readonly copy: WorkingCopy,
        private readonly emit: Emit,
    ) {
        this.projectPath = `/projects/${boot.project.id}`;
    }

    async listSaves(): Promise<{ saves: SaveJson[]; manualLimit: number }> {
        return this.api.json("GET", `${this.projectPath}/saves`);
    }

    async emitSaves(): Promise<void> {
        const { saves, manualLimit } = await this.listSaves();
        this.emit({ type: "saves", saves: saves.map(saveEvent), manualLimit });
    }

    // Fills the working copy from a save (downloads in parallel, `progress` reports files done).
    async loadSave(saveId: string, progress?: (done: number, total: number) => void): Promise<SaveJson> {
        const { save, manifest } = await this.api.json<{ save: SaveJson; manifest: Manifest }>(
            "GET",
            `${this.projectPath}/saves/${saveId}/manifest`,
        );
        const contents = new Map<string, Uint8Array>();
        let done = 0;
        const unique = [...new Map(manifest.files.map((f) => [f.hash, f])).values()];
        await parallel(unique, PARALLEL, async (file) => {
            contents.set(file.hash, await this.api.bytes(`${this.projectPath}/blobs/${file.hash}`));
            progress?.(++done, unique.length);
        });
        // Replace the working copy only after every download succeeded.
        this.copy.clear();
        this.copy.ensureRoot();
        for (const file of manifest.files) this.copy.write(file.path, contents.get(file.hash)!, file.hash);
        return save;
    }

    // The most recent save of any kind (the editor continues from it).
    async latestSaveId(): Promise<string | null> {
        const { saves } = await this.listSaves();
        let latest: SaveJson | null = null;
        for (const save of saves) if (!latest || save.createdAt > latest.createdAt) latest = save;
        return latest?.id ?? null;
    }

    // Uploads one blob; large ones in resumable chunks. `onProgress` gets the bytes sent so far.
    async uploadBlob(hash: string, data: Uint8Array, onProgress?: (loaded: number) => void): Promise<void> {
        await uploadBlob(this.api, this.projectPath, this.boot.limits, hash, data, onProgress);
    }

    // Uploads every file of the manifest the server does not have from this user.
    async uploadMissing(manifest: Manifest, hashes?: string[]): Promise<void> {
        const wanted = hashes ?? manifest.files.map((f) => f.hash);
        const { missing } = await this.api.json<{ missing: string[] }>("POST", `${this.projectPath}/blobs/missing`, {
            hashes: [...new Set(wanted)],
        });
        const byHash = new Map(manifest.files.map((f) => [f.hash, f]));
        await parallel(missing, PARALLEL, async (hash) => {
            const file = byHash.get(hash);
            if (file) await this.uploadBlob(hash, this.copy.read(file.path));
        });
    }

    async save(kind: "autosave" | "manual", label: string, replace?: string): Promise<{ save: SaveJson; replaced?: string }> {
        const manifest = await this.copy.manifest();
        await this.uploadMissing(manifest);
        if (replace) await this.api.json("DELETE", `${this.projectPath}/saves/${replace}`);
        const send = () =>
            kind === "autosave"
                ? this.api.json<SaveJson>("PUT", `${this.projectPath}/saves/autosave`, { manifest })
                : this.api.json<SaveJson>("POST", `${this.projectPath}/saves`, { manifest, label });
        try {
            return { save: await send(), replaced: replace };
        } catch (error) {
            // A blob vanished between the check and the save (garbage collection): upload it and retry once.
            if (error instanceof ApiError && error.code === "missing_blobs") {
                const missing = (error.details as { missing?: string[] } | undefined)?.missing ?? [];
                await this.uploadMissing(manifest, missing);
                return { save: await send(), replaced: replace };
            }
            throw error;
        }
    }

    async deleteSave(id: string): Promise<void> {
        await this.api.json("DELETE", `${this.projectPath}/saves/${id}`);
    }
}
