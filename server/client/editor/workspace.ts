// The local folder (Architecture 12.2): the working copy mirrored to a folder the user picked, so the
// project's files can be edited in a native IDE. FileSystemObserver reports changes where available;
// otherwise the folder is polled every two seconds. The editor's own writes are recognized by content hash
// and not reported back. The folder handle is kept in IndexedDB per project; after a reload the browser
// needs one click to grant access again.

import type { Emit } from "./types.js";
import { sha256Hex, type WorkingCopy } from "./workingCopy.js";

const SKIP = new Set(["node_modules", "build", "dist"]);
const POLL_MS = 2000;

interface FolderEntry {
    size: number;
    lastModified: number;
    hash?: string;
}

type DirectoryHandle = FileSystemDirectoryHandle & {
    queryPermission(options: { mode: "readwrite" }): Promise<PermissionState>;
    requestPermission(options: { mode: "readwrite" }): Promise<PermissionState>;
    entries(): AsyncIterableIterator<[string, FileSystemHandle]>;
};

declare global {
    interface Window {
        showDirectoryPicker?: (options?: { id?: string; mode?: "read" | "readwrite" }) => Promise<FileSystemDirectoryHandle>;
        FileSystemObserver?: new (callback: () => void) => { observe(handle: FileSystemHandle, options?: { recursive: boolean }): Promise<void>; disconnect(): void };
    }
}

// --- IndexedDB: one stored folder handle per project ---------------------------------------------------

function idb(): Promise<IDBDatabase> {
    return new Promise((resolve, reject) => {
        const request = indexedDB.open("verteron-editor", 1);
        request.onupgradeneeded = () => request.result.createObjectStore("workspaces");
        request.onsuccess = () => resolve(request.result);
        request.onerror = () => reject(request.error);
    });
}

async function idbRun<T>(mode: IDBTransactionMode, run: (store: IDBObjectStore) => IDBRequest<T>): Promise<T> {
    const db = await idb();
    try {
        return await new Promise<T>((resolve, reject) => {
            const request = run(db.transaction("workspaces", mode).objectStore("workspaces"));
            request.onsuccess = () => resolve(request.result);
            request.onerror = () => reject(request.error);
        });
    } finally {
        db.close();
    }
}

export class Workspace {
    private handle: DirectoryHandle | null = null;
    private known = new Map<string, FolderEntry>(); // folder state after the last sync
    private pending: { folder: Map<string, FolderEntry> } | null = null; // waiting for a conflict decision
    private timer: number | null = null;
    private observer: { disconnect(): void } | null = null;
    private scanning = false;

    constructor(private readonly projectId: string, private readonly copy: WorkingCopy, private readonly emit: Emit) {}

    static supported(): boolean {
        return typeof window.showDirectoryPicker === "function";
    }

    connected(): boolean {
        return this.handle !== null && this.pending === null;
    }

    // At start-up: report whether a folder was used before (it needs a click to reconnect).
    async restore(): Promise<void> {
        if (!Workspace.supported()) {
            this.emit({ type: "workspace", state: "unsupported" });
            return;
        }
        const handle = (await idbRun("readonly", (s) => s.get(this.projectId)).catch(() => undefined)) as DirectoryHandle | undefined;
        if (!handle) return;
        if ((await handle.queryPermission({ mode: "readwrite" })) === "granted") await this.connect(handle);
        else this.emit({ type: "workspace", state: "needs_permission", name: handle.name });
    }

    async open(): Promise<void> {
        if (!window.showDirectoryPicker) return;
        let handle: DirectoryHandle;
        try {
            handle = (await window.showDirectoryPicker({ id: `verteron-${this.projectId.slice(0, 8)}`, mode: "readwrite" })) as DirectoryHandle;
        } catch {
            return; // the user cancelled the picker
        }
        await idbRun("readwrite", (s) => s.put(handle, this.projectId)).catch(() => undefined);
        await this.connect(handle);
    }

    async reconnect(): Promise<void> {
        const handle = (await idbRun("readonly", (s) => s.get(this.projectId)).catch(() => undefined)) as DirectoryHandle | undefined;
        if (!handle) return this.open();
        if ((await handle.requestPermission({ mode: "readwrite" })) !== "granted") {
            this.emit({ type: "workspace", state: "needs_permission", name: handle.name, message: "Access to the folder was not granted." });
            return;
        }
        await this.connect(handle);
    }

    async disconnect(): Promise<void> {
        this.stopWatching();
        this.handle = null;
        this.pending = null;
        this.known.clear();
        await idbRun("readwrite", (s) => s.delete(this.projectId)).catch(() => undefined);
        this.emit({ type: "workspace", state: "none" });
    }

    private async connect(handle: DirectoryHandle): Promise<void> {
        this.stopWatching();
        this.handle = handle;
        const folder = await this.scan();
        const conflicts: string[] = [];
        for (const file of this.copy.list()) {
            const entry = folder.get(file.path);
            if (!entry) continue;
            entry.hash = await sha256Hex(await this.readFolderFile(file.path));
            if (entry.hash !== (await this.copy.hash(file))) conflicts.push(file.path);
        }
        if (conflicts.length > 0) {
            this.pending = { folder };
            this.emit({ type: "workspace", state: "conflict", name: handle.name, files: conflicts });
            return;
        }
        await this.merge(folder, false);
    }

    async resolve(useFolder: boolean): Promise<void> {
        if (!this.pending) return;
        const { folder } = this.pending;
        this.pending = null;
        await this.merge(folder, useFolder);
    }

    // Copies one-sided files across; for files on both sides the chosen side wins.
    private async merge(folder: Map<string, FolderEntry>, useFolder: boolean): Promise<void> {
        const changed: string[] = [];
        const projectFiles = new Set(this.copy.list().map((f) => f.path));
        for (const [path] of folder) {
            if (!projectFiles.has(path) || useFolder) {
                const data = await this.readFolderFile(path);
                const hash = await sha256Hex(data);
                if (projectFiles.has(path) && hash === (await this.copy.hash(this.copy.list().find((f) => f.path === path)!))) continue;
                this.copy.write(path, data, hash);
                changed.push(path);
            }
        }
        for (const path of projectFiles) {
            if (!folder.has(path) || !useFolder) await this.writeFolderFile(path, this.copy.read(path));
        }
        this.known = await this.scan();
        this.emit({ type: "workspace", state: "connected", name: this.handle!.name });
        if (changed.length > 0) this.emit({ type: "files_changed", paths: changed, source: "workspace" });
        this.startWatching();
    }

    // The editor changed files of the working copy: write them to the folder.
    async mirror(paths: string[]): Promise<void> {
        if (!this.connected()) return;
        for (const path of paths) {
            if (this.copy.exists(path)) await this.writeFolderFile(path, this.copy.read(path));
        }
    }

    // The editor removed files or folders of the working copy (file manager): remove them from the folder.
    async remove(paths: string[]): Promise<void> {
        if (!this.connected()) return;
        for (const path of paths) {
            try {
                const { dir, name } = await this.folderFor(path, false);
                await dir.removeEntry(name, { recursive: true });
            } catch {
                // already gone
            }
            for (const known of [...this.known.keys()]) {
                if (known === path || known.startsWith(`${path}/`)) this.known.delete(known);
            }
        }
    }

    private startWatching(): void {
        if (window.FileSystemObserver && this.handle) {
            try {
                const observer = new window.FileSystemObserver(() => void this.poll());
                void observer.observe(this.handle, { recursive: true }).catch(() => this.startPolling());
                this.observer = observer;
                return;
            } catch {
                // fall back to polling
            }
        }
        this.startPolling();
    }

    private startPolling(): void {
        this.observer = null;
        this.timer = window.setInterval(() => void this.poll(), POLL_MS);
    }

    private stopWatching(): void {
        this.observer?.disconnect();
        this.observer = null;
        if (this.timer !== null) window.clearInterval(this.timer);
        this.timer = null;
    }

    private async poll(): Promise<void> {
        if (this.scanning || !this.connected()) return;
        this.scanning = true;
        try {
            const folder = await this.scan();
            const changed: string[] = [];
            for (const [path, entry] of folder) {
                const before = this.known.get(path);
                if (before && before.size === entry.size && before.lastModified === entry.lastModified) {
                    entry.hash = before.hash;
                    continue;
                }
                const data = await this.readFolderFile(path);
                entry.hash = await sha256Hex(data);
                const current = this.copy.exists(path) ? await sha256Hex(this.copy.read(path)) : null;
                if (current === entry.hash) continue; // our own write, or no real change
                this.copy.write(path, data, entry.hash);
                changed.push(path);
            }
            this.known = folder;
            if (changed.length > 0) this.emit({ type: "files_changed", paths: changed, source: "workspace" });
        } catch (error) {
            this.stopWatching();
            this.emit({ type: "workspace", state: "needs_permission", name: this.handle?.name ?? "", message: `The folder is no longer accessible (${(error as Error).message}).` });
        } finally {
            this.scanning = false;
        }
    }

    private async scan(): Promise<Map<string, FolderEntry>> {
        const result = new Map<string, FolderEntry>();
        const walk = async (dir: DirectoryHandle, prefix: string) => {
            for await (const [name, entry] of dir.entries()) {
                if (name.startsWith(".") || SKIP.has(name)) continue;
                const path = prefix ? `${prefix}/${name}` : name;
                if (entry.kind === "directory") await walk(entry as DirectoryHandle, path);
                else {
                    const file = await (entry as FileSystemFileHandle).getFile();
                    result.set(path, { size: file.size, lastModified: file.lastModified });
                }
            }
        };
        if (this.handle) await walk(this.handle, "");
        return result;
    }

    private async folderFor(path: string, create: boolean): Promise<{ dir: FileSystemDirectoryHandle; name: string }> {
        const parts = path.split("/");
        const name = parts.pop()!;
        let dir: FileSystemDirectoryHandle = this.handle!;
        for (const part of parts) dir = await dir.getDirectoryHandle(part, { create });
        return { dir, name };
    }

    private async readFolderFile(path: string): Promise<Uint8Array> {
        const { dir, name } = await this.folderFor(path, false);
        const file = await (await dir.getFileHandle(name)).getFile();
        return new Uint8Array(await file.arrayBuffer());
    }

    private async writeFolderFile(path: string, data: Uint8Array): Promise<void> {
        const { dir, name } = await this.folderFor(path, true);
        const handle = await dir.getFileHandle(name, { create: true });
        const writable = await handle.createWritable();
        await writable.write(data as Uint8Array<ArrayBuffer>);
        await writable.close();
        const file = await handle.getFile();
        this.known.set(path, { size: file.size, lastModified: file.lastModified, hash: await sha256Hex(data) });
    }
}
