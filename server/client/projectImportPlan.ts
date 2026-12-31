// What an exported project zip turns into (Import project on the Projects page): no DOM or network, so the
// server tests check it directly.

import type { ZipEntry } from "./editor/unzip.js";

export interface ImportPlan {
    name: string;
    files: ZipEntry[];
    skipped: string[]; // hidden or system files (.git, __MACOSX, .DS_Store, ...)
}

// Hidden files are not part of a project (as in the editor's working copy), except `.vtkeep` (an empty folder).
const HIDDEN = /(^|\/)(\.(?!vtkeep$)|__MACOSX(\/|$))/;
// The folders of a project's root: a zip whose files all sit in one of these has no extra top folder.
const PROJECT_FOLDERS = new Set(["assets", "build", "scenes", "settings", "shaders", "src"]);

// What a zip turns into: the project name from the file name, the files without a common top folder.
export function planImport(fileName: string, entries: ZipEntry[]): ImportPlan {
    if (entries.some((e) => e.path === "game.pak" || e.path.endsWith("/game.pak"))) {
        throw new Error("This is an exported game (-game.zip), which can be hosted but not edited. Import the -project.zip instead.");
    }
    const skipped: string[] = [];
    let files = entries.filter((e) => {
        const hidden = HIDDEN.test(e.path);
        if (hidden) skipped.push(e.path);
        return !hidden;
    });
    if (files.length === 0) throw new Error("The zip holds no project files.");
    // Zipped by hand from the project folder: one folder around everything.
    const first = files[0]!.path.split("/")[0]!;
    if (!PROJECT_FOLDERS.has(first) && files.every((f) => f.path.startsWith(`${first}/`))) {
        files = files.map((f) => ({ path: f.path.slice(first.length + 1), data: f.data }));
    }
    if (!files.some((f) => f.path.startsWith("scenes/") || f.path.startsWith("src/") || f.path.startsWith("assets/"))) {
        throw new Error("The zip does not look like a Verteron project (no scenes/, src/ or assets/ folder).");
    }
    const base = fileName.replace(/\.zip$/i, "").replace(/-project$/i, "").trim();
    return { name: (base || "Imported project").slice(0, 80), files, skipped };
}
