// Assembles the Verteron SDK package (Architecture 11.2) into <out>/verteron-sdk-<version>/:
//   bin/vt, bin/vt.mjs       the vt tool (server/src/compiler bundled into one script: the compiler service's
//                            own pipeline)
//   include/verteron/        the SDK headers
//   cmake/                   the CMake package (find_package(VerteronSDK))
//   templates/               the starter game, scene, assets and project CMakeLists.txt (vt new)
//   player/                  the Verteron player for vt export (from the web runtime build)
//   module-flags.json, module-imports.txt, emsdk-version, VERSION, README.md, LICENSE
// Usage: node scripts/package-sdk.mjs <out dir> [--player <dir>]   (prints the package directory)
// --player defaults to build/web-release/runtime; without a built player the package has no vt export.

import { chmod, cp, mkdir, readFile, rm, writeFile } from "node:fs/promises";
import path from "node:path";
import { fileURLToPath } from "node:url";

import { build } from "esbuild";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const repo = path.resolve(root, "..");
const sdk = path.join(repo, "sdk");
const args = process.argv.slice(2);
const playerFlag = args.indexOf("--player");
const playerDir = path.resolve(playerFlag >= 0 ? args.splice(playerFlag, 2)[1] : path.join(repo, "build", "web-release", "runtime"));
const outRoot = path.resolve(args[0] ?? path.join(root, "dist", "sdk"));
const PLAYER_FILES = ["index.html", "index.js", "index.wasm", "brand/verteron-icon.svg", "brand/verteron-logo-dark.svg"];
const version = (await readFile(path.join(sdk, "VERSION"), "utf8")).trim();
if (!/^\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$/.test(version)) throw new Error(`sdk/VERSION is not a version: ${version}`);
const header = await readFile(path.join(sdk, "include", "verteron", "sdk.h"), "utf8");
const macro = (name) => header.match(new RegExp(`#define VT_SDK_VERSION_${name} (\\d+)`))?.[1];
const headerVersion = ["MAJOR", "MINOR", "PATCH"].map(macro).join(".");
if (headerVersion !== version.replace(/-.*$/, "")) throw new Error(`sdk/VERSION (${version}) and sdk.h (${headerVersion}) disagree`);
const out = path.join(outRoot, `verteron-sdk-${version}`);

await rm(out, { recursive: true, force: true });
await mkdir(path.join(out, "bin"), { recursive: true });
await build({
    entryPoints: [path.join(root, "src", "compiler", "vt.ts")],
    absWorkingDir: root,
    outfile: path.join(out, "bin", "vt.mjs"),
    bundle: true,
    platform: "node",
    format: "esm",
    target: "node20",
    banner: { js: "#!/usr/bin/env node" },
    legalComments: "none",
});
await writeFile(path.join(out, "bin", "vt"), '#!/bin/sh\n# The vt tool on Emscripten\'s own Node.js (emsdk_env sets EMSDK_NODE), or on the one in PATH.\nexec "${EMSDK_NODE:-node}" "$(dirname "$0")/vt.mjs" "$@"\n');
await chmod(path.join(out, "bin", "vt"), 0o755);
await chmod(path.join(out, "bin", "vt.mjs"), 0o755);
for (const entry of ["include", "cmake", "templates", "module-flags.json", "module-imports.txt", "VERSION", "README.md"]) {
    await cp(path.join(sdk, entry), path.join(out, entry), { recursive: true });
}
await cp(path.join(repo, "toolchain", "emsdk-version"), path.join(out, "emsdk-version"));
await cp(path.join(repo, "LICENSE"), path.join(out, "LICENSE"));
// The player (the same list as server/src/export/gamePackage.ts PLAYER_FILES).
const missing = [];
for (const file of PLAYER_FILES) {
    try {
        await mkdir(path.dirname(path.join(out, "player", file)), { recursive: true });
        await cp(path.join(playerDir, file), path.join(out, "player", file));
    } catch {
        missing.push(file);
    }
}
if (missing.length > 0) {
    await rm(path.join(out, "player"), { recursive: true, force: true });
    console.error(`package-sdk: no player in ${playerDir} (${missing.join(", ")}): the package has no vt export`);
}
console.log(out);
