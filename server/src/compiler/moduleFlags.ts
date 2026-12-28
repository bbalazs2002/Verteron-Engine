// The flags of a game module build, read from the SDK's module-flags.json (the single source shared with
// the vt tool, the SDK's CMake package and the engine's test fixtures).

import { readFileSync } from "node:fs";
import path from "node:path";

export interface ModuleFlags {
    compile: string[];
    link: string[];   // without the export list
    exports: string[]; // C names of the module's entry points
}

function stringList(value: unknown, key: string): string[] {
    if (!Array.isArray(value) || value.some((item) => typeof item !== "string" || item === "")) {
        throw new Error(`module-flags.json: "${key}" must be a list of strings`);
    }
    return value as string[];
}

export function loadModuleFlags(sdkDir: string): ModuleFlags {
    const parsed = JSON.parse(readFileSync(path.join(sdkDir, "module-flags.json"), "utf8")) as Record<string, unknown>;
    return {
        compile: stringList(parsed["compile"], "compile"),
        link: stringList(parsed["link"], "link"),
        exports: stringList(parsed["exports"], "exports"),
    };
}

// The link flag that keeps exactly the module's entry points.
export function exportFlag(flags: ModuleFlags): string {
    return "-sEXPORTED_FUNCTIONS=" + flags.exports.map((name) => "_" + name).join(",");
}
