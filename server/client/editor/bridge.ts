// The editor page's project bridge (window.verteronBridge). The app service injects it with the project's
// bootstrap before the engine script. Before main() runs it fills the working copy (/project) from the
// latest save; afterwards it carries out the editor's requests (save, restore, import, local folder, code
// editor, export) and queues events that the editor polls every frame (editor/app/WebProjectHost.cpp).

import { Api, ApiError } from "./api.js";
import { GameBuilder } from "./builder.js";
import { CodeEditor } from "./codeEditor.js";
import { ProjectSync, saveEvent } from "./sync.js";
import type { Bootstrap, BridgeEvent, BridgeRequest, EmscriptenModule } from "./types.js";
import { Workspace } from "./workspace.js";
import { WorkingCopy, sha256Hex } from "./workingCopy.js";
import { buildZip } from "./zip.js";
import { planImport } from "../projectImportPlan.js";
import { readZip } from "./unzip.js";
import { assembleGameExport, PLAYER_FILES } from "../../src/export/gamePackage.js";

declare global {
    interface Window {
        verteronProject?: Bootstrap;
        verteronBridge?: unknown;
        verteronShowError?: (message: string, detailsHtml?: string) => void;
        verteronTraceMark?: (name: string) => void;
        Module: EmscriptenModule;
    }
}

const AUTOSAVE_SECONDS = 120;

function start(boot: Bootstrap): void {
    const Module = window.Module;
    const api = new Api(boot.api, boot.csrf, boot.userId);
    const events: BridgeEvent[] = [];
    const emit = (event: BridgeEvent) => events.push(event);
    let copy: WorkingCopy | null = null;
    let sync: ProjectSync | null = null;
    let workspace: Workspace | null = null;
    let code: CodeEditor | null = null;
    let builder: GameBuilder | null = null;
    let dirty = false;
    let lastSave: Promise<boolean> = Promise.resolve(true); // the outcome of the latest save request
    let running: Promise<unknown> = Promise.resolve(); // serializes saves and restores
    const queue = <T>(task: () => Promise<T>): Promise<T> => {
        const result = running.then(task, task);
        running = result.catch(() => undefined);
        return result;
    };

    const bridge = {
        ready: false,
        events,
        info: () => ({ name: boot.project.name, manualSaveLimit: boot.manualSaveLimit, autosaveSeconds: AUTOSAVE_SECONDS, engineVersion: boot.version }),
        request: (request: BridgeRequest) => {
            handle(request).catch((error: unknown) => {
                emit({ type: "message", level: "error", text: error instanceof Error ? error.message : String(error) });
            });
        },
    };
    window.verteronBridge = bridge;

    // Files changed by the user (import, code editor): mirror them to the folder and tell the engine.
    const filesChanged = (paths: string[], source: string) => {
        emit({ type: "files_changed", paths, source });
        void workspace?.mirror(paths);
    };

    async function handle(request: BridgeRequest): Promise<void> {
        if (!copy || !sync) return;
        switch (request.type) {
            case "save": {
                const kind = request["kind"] === "manual" ? "manual" : "autosave";
                let settle: (ok: boolean) => void = () => undefined;
                lastSave = new Promise<boolean>((resolve) => (settle = resolve));
                await queue(async () => {
                    try {
                        const { save, replaced } = await sync!.save(kind, String(request["label"] ?? ""), request["replace"] ? String(request["replace"]) : undefined);
                        emit({ type: "saved", kind, save: saveEvent(save), replaced: replaced ?? "" });
                        settle(true);
                    } catch (error) {
                        settle(false);
                        const e = error instanceof ApiError ? error : new ApiError(0, (error as Error).message, "error");
                        emit({ type: "save_failed", kind, code: e.code, message: e.message });
                    }
                });
                break;
            }
            case "list_saves":
                await sync.emitSaves();
                break;
            case "restore":
                await queue(async () => {
                    const save = await sync!.loadSave(String(request["id"]));
                    emit({ type: "restored", save: saveEvent(save) });
                    void workspace?.mirror(copy!.list().map((f) => f.path));
                });
                break;
            case "delete_save":
                await sync.deleteSave(String(request["id"]));
                await sync.emitSaves();
                break;
            case "export_zip":
                exportZip();
                break;
            case "export_game":
                await exportGame();
                break;
            case "import_files":
                pickFiles();
                break;
            case "import_project":
                pickProjectZip();
                break;
            case "workspace_open":
                await workspace?.open();
                break;
            case "workspace_reconnect":
                await workspace?.reconnect();
                break;
            case "workspace_disconnect":
                await workspace?.disconnect();
                break;
            case "workspace_resolve":
                await workspace?.resolve(request["use"] === "folder");
                break;
            case "open_code":
                await code?.open(String(request["path"]));
                break;
            case "files_written":
                await workspace?.mirror((request["paths"] as string[]) ?? []);
                break;
            case "files_removed":
                await workspace?.remove((request["paths"] as string[]) ?? []);
                break;
            case "build":
                builder?.request(request["force"] === true);
                break;
            case "dirty":
                dirty = request["value"] === true;
                break;
            case "leave":
                await running; // let a running save finish
                dirty = false;
                window.location.href = boot.projectsUrl;
                break;
            default:
                emit({ type: "message", level: "warning", text: `unknown request ${request.type}` });
        }
    }

    function download(blob: Blob, name: string): void {
        const url = URL.createObjectURL(blob);
        const link = document.createElement("a");
        link.href = url;
        link.download = name;
        document.body.appendChild(link);
        link.click();
        link.remove();
        setTimeout(() => URL.revokeObjectURL(url), 10_000);
    }

    function exportZip(): void {
        if (!copy) return;
        const files = copy.list().map((f) => ({ path: f.path, data: copy!.read(f.path) }));
        // "-project": the editable project (opened again from the Projects page), not the playable game.
        const name = `${boot.project.name.replace(/[^\w.-]+/g, "_") || "project"}-project.zip`;
        download(buildZip(files), name);
        emit({ type: "message", level: "info", text: `exported ${files.length} files as ${name}` });
    }

    // The playable game: the player from this server plus the project's scenes, assets and built module
    // (server/src/export/gamePackage.ts). The editor wrote the current scene into the working copy first.
    async function exportGame(): Promise<void> {
        if (!copy) return;
        try {
            const player = await Promise.all(PLAYER_FILES.map(async (path) => {
                const response = await fetch(`${boot.playerBase}/${path}`, { cache: "no-cache" });
                if (!response.ok) {
                    throw new Error(response.status === 404 ? `the player is not installed on this server (${path})` : `${path}: HTTP ${response.status}`);
                }
                return { path, data: new Uint8Array(await response.arrayBuffer()) };
            }));
            const projectFiles = copy.list().map((f) => ({ path: f.path, data: copy!.read(f.path) }));
            const result = assembleGameExport({ name: boot.project.name, engine: boot.version, projectFiles, player });
            for (const warning of result.warnings) emit({ type: "message", level: "warning", text: `export: ${warning}` });
            const zip = buildZip(result.files.map((f) => ({ path: `${result.folder}/${f.path}`, data: f.data })));
            // "-game": the playable game for hosting, not the project.
            const zipName = `${result.folder}-game.zip`;
            download(zip, zipName);
            const megabytes = (zip.size / (1024 * 1024)).toFixed(1);
            emit({ type: "message", level: "info", text: `exported the game as ${zipName} (${result.packaged.length} project files, ${megabytes} MB); see HOSTING.md inside` });
        } catch (error) {
            emit({ type: "message", level: "error", text: `game export failed: ${(error as Error).message}` });
        }
    }

    // --- Import: file picker and drag and drop ------------------------------------------------------------

    // Import project: an exported -project.zip replaces the project's files. The editor queued a manual save
    // ("Before import") just before this request; the import waits for it and stops if it failed. The
    // imported state is reloaded like a restore and saved as an autosave.
    function pickProjectZip(): void {
        const before = lastSave;
        const input = document.createElement("input");
        input.type = "file";
        input.accept = ".zip,application/zip";
        input.addEventListener("change", () => {
            const file = input.files?.[0];
            if (!file) return;
            // The editor shows a blocking window from the first "import" event until "done" or "failed".
            emit({ type: "import", state: "running", text: `Reading ${file.name}` });
            void replaceWithZip(file, before).then(
                () => emit({ type: "import", state: "done", text: "" }),
                (error: unknown) => emit({ type: "import", state: "failed", text: (error as Error).message ?? String(error) }),
            );
        });
        input.click();
    }

    async function replaceWithZip(file: File, before: Promise<boolean>): Promise<void> {
        emit({ type: "message", level: "info", text: `import project: reading ${file.name}` });
        const plan = planImport(file.name, await readZip(new Uint8Array(await file.arrayBuffer())));
        const tooLarge = plan.files.find((f) => f.data.length > boot.limits.maxBlobBytes);
        if (tooLarge) throw new Error(`${tooLarge.path} is larger than the ${Math.round(boot.limits.maxBlobBytes / 1048576)} MB a file may have.`);
        emit({ type: "import", state: "running", text: "Waiting for the save before the import" });
        if (!(await before)) throw new Error("the project could not be saved first, so nothing was replaced (see the save error).");
        emit({ type: "import", state: "running", text: `Writing ${plan.files.length} files` });
        await queue(async () => {
            copy!.clear();
            copy!.ensureRoot();
            for (const entry of plan.files) copy!.write(entry.path, entry.data);
            emit({ type: "message", level: "info", text: `import project: ${plan.files.length} files from ${file.name}; saving` });
            emit({ type: "import", state: "running", text: "Saving the imported project" });
            const { save } = await sync!.save("autosave", "");
            emit({ type: "restored", save: saveEvent(save) });
            void workspace?.mirror(copy!.list().map((f) => f.path));
        });
        await sync!.emitSaves();
        emit({ type: "message", level: "info", text: `import project: the project now holds ${file.name}; the previous state is the version "Before import"` });
    }

    function pickFiles(): void {
        const input = document.createElement("input");
        input.type = "file";
        input.multiple = true;
        input.addEventListener("change", () => {
            if (input.files) void importFiles([...input.files]);
        });
        input.click();
    }

    async function importFiles(files: File[]): Promise<void> {
        if (!copy || !sync) return;
        const accepted: Array<{ file: File; path: string; data: Uint8Array; hash: string }> = [];
        for (const file of files) {
            if (file.size > boot.limits.maxBlobBytes) {
                emit({ type: "upload", name: file.name, path: `assets/${file.name}`, loaded: 0, total: file.size, state: "failed", error: "The file is too large." });
                continue;
            }
            const name = file.name.replace(/[\\/:*?"<>|\u0000-\u001f]/g, "_");
            const data = new Uint8Array(await file.arrayBuffer());
            const hash = await sha256Hex(data);
            const path = `assets/${name}`;
            copy.write(path, data, hash);
            accepted.push({ file, path, data, hash });
        }
        if (accepted.length === 0) return;
        // The engine imports right away (an OBJ finds its MTL and textures from the same drop).
        filesChanged(accepted.map((a) => a.path), "upload");
        // The bytes go to the server now, so the next save only references them.
        for (const item of accepted) {
            const name = item.file.name;
            const total = item.data.length;
            emit({ type: "upload", name, path: item.path, loaded: 0, total, state: "running" });
            try {
                const { missing } = await api.json<{ missing: string[] }>("POST", `/projects/${boot.project.id}/blobs/missing`, { hashes: [item.hash] });
                if (missing.length > 0) {
                    let last = 0;
                    await sync.uploadBlob(item.hash, item.data, (loaded) => {
                        if (loaded - last >= total / 50 || loaded === total) {
                            last = loaded;
                            emit({ type: "upload", name, loaded, total, state: "running" });
                        }
                    });
                }
                emit({ type: "upload", name, path: item.path, loaded: total, total, state: "done" });
            } catch (error) {
                emit({ type: "upload", name, loaded: 0, total, state: "failed", error: (error as Error).message });
            }
        }
    }

    function installDropzone(): void {
        const overlay = document.createElement("div");
        overlay.id = "vt-drop";
        overlay.textContent = "Drop files to upload them into assets/";
        const style = document.createElement("style");
        style.textContent = `#vt-drop { position: fixed; inset: 12px; z-index: 40; display: none; align-items: center;
            justify-content: center; border: 2px dashed #f59e0b; border-radius: 10px; background: rgba(11,13,18,.82);
            color: #fbbf24; font: 600 16px var(--font-sans, sans-serif); pointer-events: none; }`;
        document.head.appendChild(style);
        document.body.appendChild(overlay);
        let depth = 0;
        const hasFiles = (event: DragEvent) => !!event.dataTransfer && [...event.dataTransfer.types].includes("Files");
        window.addEventListener("dragenter", (event) => {
            if (!hasFiles(event)) return;
            event.preventDefault();
            if (++depth === 1) overlay.style.display = "flex";
        });
        window.addEventListener("dragover", (event) => {
            if (hasFiles(event)) event.preventDefault();
        });
        window.addEventListener("dragleave", () => {
            if (--depth <= 0) {
                depth = 0;
                overlay.style.display = "none";
            }
        });
        window.addEventListener("drop", (event) => {
            if (!hasFiles(event)) return;
            event.preventDefault();
            depth = 0;
            overlay.style.display = "none";
            void importFiles([...(event.dataTransfer?.files ?? [])]);
        });
    }

    // --- Page lifecycle ---------------------------------------------------------------------------------

    document.addEventListener("visibilitychange", () => {
        // The frame loop stops in hidden tabs, so the engine is asked directly to write an autosave.
        if (document.visibilityState === "hidden" && dirty) Module._vt_editor_autosave_now?.();
    });
    window.addEventListener("beforeunload", (event) => {
        if (dirty) {
            Module._vt_editor_autosave_now?.();
            event.preventDefault();
        }
    });

    // --- Before main(): fill the working copy from the latest save ------------------------------------------

    const preRun = () => {
        Module.addRunDependency("verteron-project");
        copy = new WorkingCopy(Module.FS);
        copy.ensureRoot();
        sync = new ProjectSync(api, boot, copy, emit);
        workspace = new Workspace(boot.project.id, copy, emit);
        code = new CodeEditor(copy, boot.staticBase, (path) => filesChanged([path], "code"));
        builder = new GameBuilder(api, boot.project.id, copy, emit, (paths) => filesChanged(paths, "build"), boot.version);
        (async () => {
            window.verteronTraceMark?.("loading the project files");
            const latest = await sync!.latestSaveId();
            if (latest) {
                await sync!.loadSave(latest, (done, total) => Module.setStatus?.(`Loading project files ${done}/${total}`));
            }
            window.verteronTraceMark?.("project files loaded");
            await sync!.emitSaves();
            bridge.ready = true;
            Module.removeRunDependency("verteron-project");
            installDropzone();
            await workspace!.restore();
        })().catch((error: unknown) => {
            window.verteronShowError?.("The project could not be loaded", `<p>${String((error as Error).message ?? error).replace(/[<>&]/g, "")}</p>`);
        });
    };
    const existing = Module.preRun;
    Module.preRun = [...(Array.isArray(existing) ? existing : existing ? [existing] : []), preRun];
}

if (window.verteronProject && window.Module) start(window.verteronProject);
