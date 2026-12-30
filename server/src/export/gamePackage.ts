// The game export (Architecture 18), shared by the editor page (server/client/editor) and the SDK's vt
// tool: picks a project's runtime files, packs them into game.pak (the format engine/asset/GamePackage.h
// reads) with a project.json manifest, and lays out the exported folder around the player.
//
//   <game>/index.html   the player page (names game.pak in <meta name="verteron-package">)
//   <game>/index.js, index.wasm, brand/...   the player (build/web-release/runtime)
//   <game>/game.pak     scenes/, assets/, settings/input.vtinput, build/game.wasm, project.json
//   <game>/HOSTING.md, serve.py   how to host it (COOP/COEP, MIME types) and a local test server

import { hostingGuide, SERVE_PY } from "./templates.js";

export const PACKAGE_MAGIC = "VTPAK001";
export const PACKAGE_NAME = "game.pak";
export const MANIFEST_PATH = "project.json";
export const DEFAULT_SCENE = "scenes/main.vtscene";
export const MODULE_PATH = "build/game.wasm";
// The player's files, relative to its directory (what the runtime build produces).
export const PLAYER_FILES = ["index.html", "index.js", "index.wasm", "brand/verteron-icon.svg", "brand/verteron-logo-dark.svg"];

export interface ExportFile {
    path: string;
    data: Uint8Array;
}

export interface GameExport {
    folder: string;      // top-level folder name inside the archive
    files: ExportFile[]; // paths relative to that folder
    packaged: string[];  // project paths inside game.pak
    warnings: string[];
}

// The same rules as IsSafePackagePath (C++): relative, no empty/"."/".." segments, no "\" ":" or controls.
export function isSafePackagePath(path: string): boolean {
    if (path.length === 0 || path.startsWith("/") || path.endsWith("/")) return false;
    if (new TextEncoder().encode(path).length > 1024) return false;
    if (/[\u0000-\u001f\u007f\\:]/.test(path)) return false;
    return path.split("/").every((segment) => segment !== "" && segment !== "." && segment !== "..");
}

// The project's input bindings (the editor's Input panel; engine/input/InputActions.h).
export const INPUT_BINDINGS_PATH = "settings/input.vtinput";

// Project files the game needs at run time: the scenes, the assets, the input bindings and the built module.
// Sources, the build cache and editor-only files stay out.
export function isGameFile(path: string): boolean {
    return path.startsWith("scenes/") || path.startsWith("assets/") || path === INPUT_BINDINGS_PATH || path === MODULE_PATH;
}

export function buildGamePackage(files: ExportFile[]): Uint8Array {
    const encoder = new TextEncoder();
    const names = files.map((f) => encoder.encode(f.path));
    for (const file of files) {
        if (!isSafePackagePath(file.path)) throw new Error(`invalid package path '${file.path}'`);
    }
    if (new Set(files.map((f) => f.path)).size !== files.length) throw new Error("duplicate package paths");
    let tableBytes = 16;
    for (const name of names) tableBytes += 4 + name.length + 16;
    const total = tableBytes + files.reduce((sum, f) => sum + f.data.length, 0);
    const out = new Uint8Array(total);
    const view = new DataView(out.buffer);
    out.set(encoder.encode(PACKAGE_MAGIC), 0);
    view.setUint32(8, files.length, true);
    view.setUint32(12, 0, true);
    let cursor = 16;
    let offset = tableBytes;
    files.forEach((file, i) => {
        const name = names[i]!;
        view.setUint32(cursor, name.length, true);
        out.set(name, cursor + 4);
        cursor += 4 + name.length;
        view.setBigUint64(cursor, BigInt(offset), true);
        view.setBigUint64(cursor + 8, BigInt(file.data.length), true);
        cursor += 16;
        out.set(file.data, offset);
        offset += file.data.length;
    });
    return out;
}

export function gameManifest(options: { name: string; engine: string; scene?: string; module?: boolean }): string {
    const manifest: Record<string, unknown> = {
        format: "verteron.game",
        version: 1,
        name: options.name,
        scene: options.scene ?? DEFAULT_SCENE,
    };
    if (options.module) manifest["module"] = MODULE_PATH;
    manifest["engine"] = options.engine;
    return JSON.stringify(manifest, null, 2) + "\n";
}

// A file and folder name from the game's name ("My Game!" -> "My_Game").
export function exportFolderName(name: string): string {
    return name.replace(/[^\w.-]+/g, "_").replace(/^[._]+|_+$/g, "") || "game";
}

function escapeHtml(text: string): string {
    return text.replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]!);
}

// The player page of the game: its title and the package it loads.
export function playerPage(html: string, name: string): string {
    const meta = `<meta name="verteron-package" content="${PACKAGE_NAME}">`;
    if (!html.includes("</head>")) throw new Error("the player page has no </head>");
    return html
        .replace(/<title>[^<]*<\/title>/, `<title>${escapeHtml(name)}</title>`)
        .replace("</head>", `  ${meta}\n</head>`);
}

export function assembleGameExport(options: {
    name: string;
    engine: string;
    projectFiles: ExportFile[]; // the whole working copy; the game's files are picked here
    player: ExportFile[];       // PLAYER_FILES with their contents
    hasSources?: boolean;       // the project has game code (default: projectFiles holds src/ files)
}): GameExport {
    const warnings: string[] = [];
    const game = options.projectFiles.filter((f) => isGameFile(f.path)).sort((a, b) => a.path.localeCompare(b.path));
    if (!game.some((f) => f.path === DEFAULT_SCENE)) throw new Error(`the project has no scene (${DEFAULT_SCENE})`);
    const hasModule = game.some((f) => f.path === MODULE_PATH);
    const hasSources = options.hasSources ?? options.projectFiles.some((f) => f.path.startsWith("src/"));
    if (hasSources && !hasModule) {
        warnings.push("the project has game code but no built module (build/game.wasm): the game runs without it");
    }
    const unsafe = game.filter((f) => !isSafePackagePath(f.path));
    for (const file of unsafe) warnings.push(`skipped '${file.path}' (not a portable file name)`);
    const packaged = game.filter((f) => isSafePackagePath(f.path));
    const encoder = new TextEncoder();
    const manifest = { path: MANIFEST_PATH, data: encoder.encode(gameManifest({ name: options.name, engine: options.engine, module: hasModule })) };
    const pak = buildGamePackage([manifest, ...packaged]);

    const files: ExportFile[] = [];
    for (const path of PLAYER_FILES) {
        const file = options.player.find((f) => f.path === path);
        if (!file) throw new Error(`the player file ${path} is missing`);
        files.push(path === "index.html"
            ? { path, data: encoder.encode(playerPage(new TextDecoder().decode(file.data), options.name)) }
            : file);
    }
    files.push({ path: PACKAGE_NAME, data: pak });
    files.push({ path: "HOSTING.md", data: encoder.encode(hostingGuide(options.name, options.engine)) });
    files.push({ path: "serve.py", data: encoder.encode(SERVE_PY) });
    return { folder: exportFolderName(options.name), files, packaged: packaged.map((f) => f.path), warnings };
}
