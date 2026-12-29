// The project's working copy in the Emscripten file system (/project): listing, reading, writing and the
// content hashes of its files (SHA-256, cached by size and modification time so unchanged assets are not
// hashed again on every save).

import type { EmscriptenFs, Manifest } from "./types.js";

export const ROOT = "/project";

// .git, .DS_Store, editor temp files; but `.vtkeep` (an empty folder created in the editor's file manager)
// is saved so that the folder survives a reload.
const HIDDEN = /(^|\/)\.(?!vtkeep$)/;

export interface WorkingFile {
    path: string;
    size: number;
    mtime: number;
}

export async function sha256Hex(data: Uint8Array): Promise<string> {
    // subtle.digest refuses views of shared memory; MEMFS files are ordinary buffers, copy just in case.
    const view = data.buffer instanceof ArrayBuffer ? data : new Uint8Array(data);
    const digest = await crypto.subtle.digest("SHA-256", view as Uint8Array<ArrayBuffer>);
    return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
}

export class WorkingCopy {
    private readonly hashes = new Map<string, { size: number; mtime: number; hash: string }>();

    constructor(private readonly fs: EmscriptenFs) {}

    ensureRoot(): void {
        this.fs.mkdirTree(ROOT);
    }

    list(): WorkingFile[] {
        const files: WorkingFile[] = [];
        const walk = (dir: string, prefix: string) => {
            for (const name of this.fs.readdir(dir)) {
                if (name === "." || name === "..") continue;
                const full = `${dir}/${name}`;
                const path = prefix ? `${prefix}/${name}` : name;
                const stat = this.fs.stat(full);
                if (this.fs.isDir(stat.mode)) walk(full, path);
                else if (this.fs.isFile(stat.mode) && !HIDDEN.test(path) && !name.endsWith(".tmp")) {
                    files.push({ path, size: stat.size, mtime: stat.mtime.getTime() });
                }
            }
        };
        if (this.fs.analyzePath(ROOT).exists) walk(ROOT, "");
        files.sort((a, b) => (a.path < b.path ? -1 : 1));
        return files;
    }

    exists(path: string): boolean {
        return this.fs.analyzePath(`${ROOT}/${path}`).exists;
    }

    read(path: string): Uint8Array {
        return this.fs.readFile(`${ROOT}/${path}`);
    }

    write(path: string, data: Uint8Array, knownHash?: string): void {
        const full = `${ROOT}/${path}`;
        const slash = full.lastIndexOf("/");
        this.fs.mkdirTree(full.slice(0, slash));
        this.fs.writeFile(full, data);
        if (knownHash) {
            const stat = this.fs.stat(full);
            this.hashes.set(path, { size: stat.size, mtime: stat.mtime.getTime(), hash: knownHash });
        } else {
            this.hashes.delete(path);
        }
    }

    // Removes every file and folder of the working copy (a restore replaces it).
    clear(): void {
        const remove = (dir: string) => {
            for (const name of this.fs.readdir(dir)) {
                if (name === "." || name === "..") continue;
                const full = `${dir}/${name}`;
                if (this.fs.isDir(this.fs.stat(full).mode)) {
                    remove(full);
                    this.fs.rmdir(full);
                } else {
                    this.fs.unlink(full);
                }
            }
        };
        if (this.fs.analyzePath(ROOT).exists) remove(ROOT);
        this.hashes.clear();
    }

    async hash(file: WorkingFile): Promise<string> {
        const cached = this.hashes.get(file.path);
        if (cached && cached.size === file.size && cached.mtime === file.mtime) return cached.hash;
        const hash = await sha256Hex(this.read(file.path));
        this.hashes.set(file.path, { size: file.size, mtime: file.mtime, hash });
        return hash;
    }

    async manifest(): Promise<Manifest> {
        const files = [];
        for (const file of this.list()) files.push({ path: file.path, hash: await this.hash(file), size: file.size });
        return { format: 1, files };
    }
}
