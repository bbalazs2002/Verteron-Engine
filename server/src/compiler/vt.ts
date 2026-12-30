// vt - the Verteron SDK's command-line tool (Architecture 11.2). It builds game code on the developer's
// machine with exactly the compiler service's pipeline (same flags, source checks, import check and
// diagnostics), so code that builds here also builds on the server.
//
//   vt new <dir>            create a game project: src/game.cpp, scenes/main.vtscene, settings/input.vtinput, assets/, CMakeLists.txt (IDE
//                           support), .gitignore
//   vt build [dir]          compile <dir>/src/** into <dir>/build/game.wasm
//   vt export [dir]         the playable game for any web server (player + game.pak + HOSTING.md), the
//                           same folder the editor's File > Export game produces
//   vt check <module.wasm>  check a module's imports against the engine's allowlist
//   vt version              SDK, module ABI and toolchain versions
//
// Needs Emscripten (the version in the SDK's emsdk-version file): EMSDK must point at it (emsdk_env sets
// it), or pass --emsdk <dir>. The SDK directory is found next to this script, or given with --sdk <dir>.

import { existsSync, readFileSync } from "node:fs";
import { mkdir, mkdtemp, readdir, readFile, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

import { assembleGameExport, PACKAGE_NAME, PLAYER_FILES } from "../export/gamePackage.js";
import { GameCompiler } from "./compiler.js";
import { isSourcePath, type SourceFile } from "./sourcePolicy.js";
import { disallowedImports, importHint, loadAllowedImports, readWasmInfo } from "./wasmImports.js";

const MODULE_PATH = path.join("build", "game.wasm");
const CACHE_DIR = path.join("build", "cache");

class UsageError extends Error {}

interface Options {
    command: string;
    positional: string[];
    emsdk: string | undefined;
    sdk: string | undefined;
    out: string | undefined;
    name: string | undefined;
    player: string | undefined;
}

const VALUE_OPTIONS = { "--emsdk": "emsdk", "--sdk": "sdk", "--out": "out", "--name": "name", "--player": "player" } as const;

function parseArgs(argv: string[]): Options {
    const options: Options = {
        command: argv[0] ?? "help", positional: [], emsdk: process.env["EMSDK"], sdk: undefined,
        out: undefined, name: undefined, player: undefined,
    };
    for (let i = 1; i < argv.length; i++) {
        const arg = argv[i]!;
        if (arg in VALUE_OPTIONS) {
            const value = argv[++i];
            if (value === undefined) throw new UsageError(`${arg} needs a value`);
            options[VALUE_OPTIONS[arg as keyof typeof VALUE_OPTIONS]] = value;
        } else if (arg.startsWith("--")) {
            throw new UsageError(`unknown option ${arg}`);
        } else {
            options.positional.push(arg);
        }
    }
    return options;
}

// The SDK root holds module-flags.json. The packaged tool lives in <sdk>/bin; in the repository the
// compiled script is server/dist/src/compiler/vt.js and the SDK is sdk/.
function findSdk(given: string | undefined): string {
    const here = path.dirname(fileURLToPath(import.meta.url));
    const candidates = given ? [path.resolve(given)] : [path.resolve(here, ".."), path.resolve(here, "..", "..", "..", "..", "sdk")];
    for (const dir of candidates) {
        if (existsSync(path.join(dir, "module-flags.json")) && existsSync(path.join(dir, "include", "verteron", "sdk.h"))) return dir;
    }
    throw new UsageError(given ? `${given} is not a Verteron SDK directory` : "the SDK directory was not found; pass --sdk <dir>");
}

function sdkVersion(sdk: string): string {
    const file = path.join(sdk, "VERSION");
    return existsSync(file) ? readFileSync(file, "utf8").trim() : "unknown";
}

function abiVersion(sdk: string): string {
    const header = readFileSync(path.join(sdk, "include", "verteron", "abi.h"), "utf8");
    return /#define\s+VT_MODULE_ABI_VERSION\s+(\d+)/.exec(header)?.[1] ?? "unknown";
}

function requireEmsdk(options: Options): string {
    const dir = options.emsdk;
    if (!dir) throw new UsageError("Emscripten was not found: run emsdk_env first (it sets EMSDK), or pass --emsdk <dir>");
    if (!existsSync(path.join(dir, "upstream", "emscripten"))) throw new UsageError(`${dir} is not an emsdk directory (no upstream/emscripten)`);
    return path.resolve(dir);
}

async function collectSources(projectDir: string): Promise<{ files: SourceFile[]; skipped: string[] }> {
    const files: SourceFile[] = [];
    const skipped: string[] = [];
    const walk = async (relative: string): Promise<void> => {
        const entries = await readdir(path.join(projectDir, relative), { withFileTypes: true });
        entries.sort((a, b) => a.name.localeCompare(b.name));
        for (const entry of entries) {
            const child = relative + "/" + entry.name;
            if (entry.isDirectory()) {
                await walk(child);
            } else if (entry.isFile()) {
                if (isSourcePath(child)) files.push({ path: child, content: await readFile(path.join(projectDir, child), "utf8") });
                else skipped.push(child);
            }
        }
    };
    if (!existsSync(path.join(projectDir, "src"))) throw new UsageError(`${projectDir} has no src/ directory (create a project with "vt new")`);
    await walk("src");
    return { files, skipped };
}

// Project-relative paths in the log ("src/game.cpp:3:5: error: ...") become relative to the current
// directory, so that terminals and IDEs can open them.
function relocateLog(log: string, projectDir: string): string {
    const prefix = path.relative(process.cwd(), projectDir);
    if (prefix === "") return log;
    return log.replace(/^src\//gm, `${prefix.split(path.sep).join("/")}/src/`);
}

async function commandBuild(options: Options): Promise<number> {
    const projectDir = path.resolve(options.positional[0] ?? ".");
    const sdk = findSdk(options.sdk);
    const emsdk = requireEmsdk(options);
    const { files, skipped } = await collectSources(projectDir);
    for (const file of skipped) console.warn(`vt: skipping ${file} (not a C++ source the build accepts)`);
    if (!files.some((f) => /\.(cpp|cc|cxx)$/.test(f.path))) {
        console.error("vt: no game code: add .cpp files under src/");
        return 1;
    }
    const workRoot = await mkdtemp(path.join(tmpdir(), "verteron-build-"));
    try {
        const compiler = new GameCompiler({
            emsdkDir: emsdk,
            sdkDir: sdk,
            workRoot,
            cacheDir: path.join(projectDir, CACHE_DIR),
            compileTimeoutMs: 300_000,
            linkTimeoutMs: 300_000,
            maxModuleBytes: 8 * 1024 * 1024,
            mode: "local",
        });
        await compiler.init();
        const result = await compiler.compile(files);
        if (result.log.trim() !== "") process.stderr.write(relocateLog(result.log.endsWith("\n") ? result.log : result.log + "\n", projectDir));
        if (!result.ok || !result.module) {
            console.error(`vt: build failed: ${result.message}`);
            return 1;
        }
        const output = path.join(projectDir, MODULE_PATH);
        await mkdir(path.dirname(output), { recursive: true });
        await writeFile(output, result.module);
        console.log(`vt: ${result.message} -> ${path.relative(process.cwd(), output) || output}`);
        return 0;
    } finally {
        await rm(workRoot, { recursive: true, force: true });
    }
}

async function commandCheck(options: Options): Promise<number> {
    const file = options.positional[0];
    if (!file) throw new UsageError("vt check needs a module file");
    const sdk = findSdk(options.sdk);
    const info = readWasmInfo(await readFile(file));
    if (!info.hasDylink) {
        console.error(`vt: ${file} is not a relocatable module (link it with -sSIDE_MODULE=2)`);
        return 1;
    }
    const rejected = disallowedImports(info, loadAllowedImports(path.join(sdk, "module-imports.txt")));
    for (const item of rejected) console.error(`vt: ${file} uses '${item.name}' (${item.module}): ${importHint(item.name)}`);
    if (rejected.length > 0) {
        console.error(`vt: the module uses ${rejected.length} function${rejected.length === 1 ? "" : "s"} the engine does not provide`);
        return 1;
    }
    console.log(`vt: ${file}: imports ok`);
    return 0;
}

async function commandNew(options: Options): Promise<number> {
    const target = options.positional[0];
    if (!target) throw new UsageError("vt new needs a directory");
    const sdk = findSdk(options.sdk);
    const projectDir = path.resolve(target);
    if (existsSync(path.join(projectDir, "src"))) {
        const entries = await readdir(path.join(projectDir, "src"));
        if (entries.length > 0) {
            console.error(`vt: ${path.join(target, "src")} already exists and is not empty`);
            return 1;
        }
    }
    const name = path.basename(projectDir).replace(/[^A-Za-z0-9_]/g, "_").replace(/^([0-9])/, "_$1") || "game";
    const cmake = (await readFile(path.join(sdk, "templates", "CMakeLists.txt"), "utf8")).replaceAll("@VT_PROJECT_NAME@", name);
    await mkdir(path.join(projectDir, "src"), { recursive: true });
    await writeFile(path.join(projectDir, "src", "game.cpp"), await readFile(path.join(sdk, "templates", "game.cpp")));
    const scene = path.join(projectDir, "scenes", "main.vtscene");
    if (!existsSync(scene)) {
        await mkdir(path.dirname(scene), { recursive: true });
        await writeFile(scene, await readFile(path.join(sdk, "templates", "main.vtscene")));
    }
    // The starter assets (the path the Rider follows); files that already exist are kept.
    const assets = path.join(sdk, "templates", "assets");
    if (existsSync(assets)) {
        for (const entry of await readdir(assets, { recursive: true, withFileTypes: true })) {
            if (!entry.isFile()) continue;
            const source = path.join(entry.parentPath, entry.name);
            const destination = path.join(projectDir, "assets", path.relative(assets, source));
            if (!existsSync(destination)) {
                await mkdir(path.dirname(destination), { recursive: true });
                await writeFile(destination, await readFile(source));
            }
        }
    }
    // The starter input map (the actions the starter code asks for; the editor's Input panel edits it).
    const inputMap = path.join(projectDir, "settings", "input.vtinput");
    if (!existsSync(inputMap)) {
        await mkdir(path.dirname(inputMap), { recursive: true });
        await writeFile(inputMap, await readFile(path.join(sdk, "templates", "settings", "input.vtinput")));
    }
    if (!existsSync(path.join(projectDir, "CMakeLists.txt"))) await writeFile(path.join(projectDir, "CMakeLists.txt"), cmake);
    if (!existsSync(path.join(projectDir, ".gitignore"))) await writeFile(path.join(projectDir, ".gitignore"), "build/\n");
    console.log(`vt: created ${target} (src/game.cpp, scenes/main.vtscene, settings/input.vtinput, assets/, CMakeLists.txt). Build it with: vt build ${target}`);
    return 0;
}

// The player: <sdk>/player in the package; in the repository the web runtime build.
function findPlayer(sdk: string, given: string | undefined): string {
    const candidates = given ? [path.resolve(given)] : [path.join(sdk, "player"), path.resolve(sdk, "..", "build", "web-release", "runtime")];
    for (const dir of candidates) {
        if (PLAYER_FILES.every((file) => existsSync(path.join(dir, file)))) return dir;
    }
    throw new UsageError(given ? `${given} does not hold the player (${PLAYER_FILES.join(", ")})` : "this SDK has no player; pass --player <dir>");
}

async function listFiles(root: string, dir = ""): Promise<string[]> {
    const result: string[] = [];
    for (const entry of await readdir(path.join(root, dir), { withFileTypes: true })) {
        const relative = dir ? `${dir}/${entry.name}` : entry.name;
        if (entry.isDirectory()) result.push(...await listFiles(root, relative));
        else if (entry.isFile()) result.push(relative);
    }
    return result;
}

async function commandExport(options: Options): Promise<number> {
    const sdk = findSdk(options.sdk);
    const projectDir = path.resolve(options.positional[0] ?? ".");
    const player = findPlayer(sdk, options.player);
    const outDir = path.resolve(options.out ?? path.join(projectDir, "build", "export"));
    // Only a previous export is replaced, never a folder with other content.
    if (existsSync(outDir) && (await readdir(outDir)).length > 0 && !existsSync(path.join(outDir, PACKAGE_NAME))) {
        console.error(`vt: ${outDir} is not empty and holds no earlier export; choose another --out`);
        return 1;
    }
    const projectFiles = [];
    for (const relative of [...await listFiles(projectDir, "scenes").catch(() => []), ...await listFiles(projectDir, "assets").catch(() => [])]) {
        projectFiles.push({ path: relative, data: new Uint8Array(await readFile(path.join(projectDir, relative))) });
    }
    const module = path.join(projectDir, MODULE_PATH);
    if (existsSync(module)) projectFiles.push({ path: "build/game.wasm", data: new Uint8Array(await readFile(module)) });
    const playerFiles = await Promise.all(PLAYER_FILES.map(async (file) => ({ path: file, data: new Uint8Array(await readFile(path.join(player, file))) })));
    const name = options.name ?? path.basename(projectDir);
    let result;
    try {
        result = assembleGameExport({
            name, engine: `SDK ${sdkVersion(sdk)}`, projectFiles, player: playerFiles,
            hasSources: existsSync(path.join(projectDir, "src")),
        });
    } catch (error) {
        console.error(`vt: ${(error as Error).message}`);
        return 1;
    }
    for (const warning of result.warnings) console.warn(`vt: warning: ${warning}`);
    await rm(outDir, { recursive: true, force: true });
    for (const file of result.files) {
        const target = path.join(outDir, file.path);
        await mkdir(path.dirname(target), { recursive: true });
        await writeFile(target, file.data);
    }
    const where = path.relative(process.cwd(), outDir) || ".";
    console.log(`vt: exported ${result.packaged.length} project files to ${where}; try it with: python3 ${path.join(where, "serve.py")}`);
    return 0;
}

async function commandVersion(options: Options): Promise<number> {
    const sdk = findSdk(options.sdk);
    console.log(`Verteron SDK ${sdkVersion(sdk)} (module ABI ${abiVersion(sdk)})`);
    const pinFile = path.join(sdk, "emsdk-version");
    if (existsSync(pinFile)) console.log(`Emscripten (required): ${readFileSync(pinFile, "utf8").trim()}`);
    if (options.emsdk && existsSync(path.join(options.emsdk, "upstream", "emscripten"))) {
        const workRoot = await mkdtemp(path.join(tmpdir(), "verteron-version-"));
        try {
            const compiler = new GameCompiler({
                emsdkDir: path.resolve(options.emsdk), sdkDir: sdk, workRoot, cacheDir: workRoot,
                compileTimeoutMs: 60_000, linkTimeoutMs: 60_000, maxModuleBytes: 0, mode: "local",
            });
            console.log(`Emscripten (found): ${await compiler.init()}`);
        } finally {
            await rm(workRoot, { recursive: true, force: true });
        }
    }
    return 0;
}

const HELP = `Usage: vt <command> [options]

  vt new <dir>            create a game project (src/game.cpp, scenes/main.vtscene, assets/, CMakeLists.txt, .gitignore)
  vt build [dir]          compile <dir>/src/** into <dir>/build/game.wasm
  vt export [dir]         the playable game (player, game.pak, HOSTING.md, serve.py) in <dir>/build/export
  vt check <module.wasm>  check a module's imports against the engine's allowlist
  vt version              show the SDK, module ABI and Emscripten versions

Options:
  --emsdk <dir>  the Emscripten SDK (default: $EMSDK, set by emsdk_env)
  --sdk <dir>    the Verteron SDK (default: the directory this tool is in)
  --out <dir>    vt export: the output folder (default: <project>/build/export)
  --name <name>  vt export: the game's name (default: the project folder's name)
  --player <dir> vt export: the player files (default: the SDK's player/)
`;

async function main(argv: string[]): Promise<number> {
    const options = parseArgs(argv);
    switch (options.command) {
        case "new": return commandNew(options);
        case "build": return commandBuild(options);
        case "export": return commandExport(options);
        case "check": return commandCheck(options);
        case "version": case "--version": return commandVersion(options);
        case "help": case "--help": case "-h":
            process.stdout.write(HELP);
            return 0;
        default:
            throw new UsageError(`unknown command "${options.command}"`);
    }
}

try {
    process.exitCode = await main(process.argv.slice(2));
} catch (error) {
    if (error instanceof UsageError) {
        console.error(`vt: ${error.message}\n`);
        process.stderr.write(HELP);
        process.exitCode = 2;
    } else {
        console.error(`vt: ${error instanceof Error ? error.message : String(error)}`);
        process.exitCode = 1;
    }
}
