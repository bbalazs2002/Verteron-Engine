// Shapes shared by the bridge modules: the page bootstrap (from the app service), the Emscripten module
// parts the bridge uses, and the bridge protocol (requests from C++, events to C++; see
// editor/core/ProjectSession.h).

export interface Bootstrap {
    api: string;
    staticBase: string; // e.g. "/verteron/static"
    csrf: string;
    userId: string;
    project: { id: string; name: string; engineVersion: string };
    limits: { directBlobBytes: number; maxBlobBytes: number; chunkBytes: number };
    manualSaveLimit: number;
    projectsUrl: string;
    /** The app's browser check page, linked from the editor's error page. */
    browserCheckUrl?: string;
    playerBase: string; // the player files for game exports, e.g. "/player-app"
    version: string;    // the editor version (written into exported games)
}

export interface FsStat {
    size: number;
    mtime: Date;
    mode: number;
}

// The parts of Emscripten's FS used here (MEMFS working copy under /project).
export interface EmscriptenFs {
    mkdirTree(path: string): void;
    writeFile(path: string, data: Uint8Array | string): void;
    readFile(path: string): Uint8Array;
    readdir(path: string): string[];
    stat(path: string): FsStat;
    isDir(mode: number): boolean;
    isFile(mode: number): boolean;
    unlink(path: string): void;
    rmdir(path: string): void;
    analyzePath(path: string): { exists: boolean };
}

export interface EmscriptenModule {
    FS: EmscriptenFs;
    preRun: Array<() => void> | (() => void);
    addRunDependency(id: string): void;
    removeRunDependency(id: string): void;
    setStatus?: (text: string) => void;
    _vt_editor_autosave_now?: () => number;
}

export type BridgeEvent = Record<string, unknown> & { type: string };
export type BridgeRequest = Record<string, unknown> & { type: string };

export interface SaveJson {
    id: string;
    kind: "autosave" | "manual" | "system";
    label: string;
    engineVersion: string;
    sizeBytes: number;
    createdAt: string;
}

export interface ManifestFile {
    path: string;
    hash: string;
    size: number;
}

export interface Manifest {
    format: 1;
    files: ManifestFile[];
}

export type Emit = (event: BridgeEvent) => void;
