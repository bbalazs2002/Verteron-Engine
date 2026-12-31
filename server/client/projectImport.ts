// Import project (the Projects page): an exported project (.zip, File > Export project) becomes a new project.
// The zip is read in the browser; the files go up like the editor's saves (only what the server lacks, large
// ones in resumable chunks), then one manual save holds them, and the editor opens the project.

import { Api } from "./editor/api.js";
import { uploadBlob } from "./editor/sync.js";
import type { Manifest } from "./editor/types.js";
import { readZip } from "./editor/unzip.js";
import { planImport } from "./projectImportPlan.js";
import { sha256Hex } from "./editor/workingCopy.js";

interface Limits {
    directBlobBytes: number;
    maxBlobBytes: number;
    chunkBytes: number;
}

// Creates the project and its first save; returns the project's id.
export async function importProject(api: Api, file: File, status: (text: string) => void): Promise<string> {
    status(`Reading ${file.name}…`);
    const plan = planImport(file.name, await readZip(new Uint8Array(await file.arrayBuffer())));
    const limits = await api.json<Limits>("GET", "/limits");
    const tooLarge = plan.files.find((f) => f.data.length > limits.maxBlobBytes);
    if (tooLarge) throw new Error(`${tooLarge.path} is larger than the ${Math.round(limits.maxBlobBytes / 1048576)} MB a file may have.`);
    status("Checking the files…");
    const manifest: Manifest = { format: 1, files: [] };
    const byHash = new Map<string, Uint8Array>();
    for (const entry of plan.files) {
        const hash = await sha256Hex(entry.data);
        manifest.files.push({ path: entry.path, hash, size: entry.data.length });
        byHash.set(hash, entry.data);
    }
    const project = await api.json<{ id: string }>("POST", "/projects", { name: plan.name });
    const path = `/projects/${project.id}`;
    try {
        const { missing } = await api.json<{ missing: string[] }>("POST", `${path}/blobs/missing`, { hashes: [...byHash.keys()] });
        const total = missing.reduce((sum, hash) => sum + byHash.get(hash)!.length, 0);
        let sent = 0;
        for (const hash of missing) {
            const data = byHash.get(hash)!;
            await uploadBlob(api, path, limits, hash, data, (loaded) => {
                status(`Uploading ${Math.round(((sent + loaded) / Math.max(total, 1)) * 100)}%…`);
            });
            sent += data.length;
        }
        status("Saving…");
        await api.json("POST", `${path}/saves`, { manifest, label: `Imported from ${file.name}`.slice(0, 120) });
    } catch (error) {
        // No half-imported project stays behind (its blobs go to the garbage collection).
        await api.json("DELETE", path).catch(() => undefined);
        throw error;
    }
    return project.id;
}
