// Compiles a project's game code into a module (Architecture 11.3): checks the sources (sourcePolicy),
// compiles every translation unit with em++ under fixed flags, links a side module, and checks its
// imports. Object files are cached by content, so a build after a small change recompiles one file.
// One job at a time (the service queues); every process has a time limit and a bounded output.

import { spawn } from "node:child_process";
import { createHash, randomBytes } from "node:crypto";
import { existsSync, readdirSync } from "node:fs";
import { copyFile, mkdir, readFile, readdir, rename, rm, stat, unlink, utimes, writeFile } from "node:fs/promises";
import path from "node:path";

import { cleanLog, parseDiagnostics, type Diagnostic } from "./diagnostics.js";
import { isTranslationUnit, validateFiles, type SourceFile } from "./sourcePolicy.js";
import { exportFlag, loadModuleFlags } from "./moduleFlags.js";
import { disallowedImports, importHint, loadAllowedImports, readWasmInfo } from "./wasmImports.js";

export interface CompilerSettings {
    emsdkDir: string;   // /emsdk in the official image
    sdkDir: string;     // the Verteron SDK (include/, module-imports.txt, module-flags.json)
    workRoot: string;   // job directories (deleted after each job)
    cacheDir: string;   // object file cache (may be empty or missing)
    compileTimeoutMs: number;
    linkTimeoutMs: number;
    maxModuleBytes: number;
    // "service" (default): a minimal child environment and a frozen Emscripten cache (filled when the image
    // is built). "local" (the SDK's vt tool): the developer's own environment, and Emscripten may build its
    // libraries on first use.
    mode?: "service" | "local";
    // The engine release the service belongs to: part of every cache key, so that objects are never shared
    // between engine versions, even where the toolchain and the SDK headers did not change.
    engineVersion?: string;
}

export interface CompileOptions {
    noCache?: boolean; // compile every file again (Force rebuild); the fresh objects replace the cached ones
}

export interface CompileResult {
    ok: boolean;
    message: string;
    log: string;
    diagnostics: Diagnostic[];
    module: Buffer | null;
    cachedUnits: number;
    compiledUnits: number;
}

// Fixed flags: the SDK's module flags (module-flags.json), plus no default include paths (only the SDK and
// the libc/libc++ headers) and machine-readable diagnostics.
const EXTRA_COMPILE_FLAGS = [
    "-nostdinc", "-nostdinc++", "-Wall", "-Wextra", "-fno-color-diagnostics", "-fdiagnostics-absolute-paths",
    "-ferror-limit=50",
];
const MAX_OUTPUT_BYTES = 256 * 1024;

interface RunResult {
    code: number | null;
    output: string;
    timedOut: boolean;
}

function run(command: string, args: string[], cwd: string, timeoutMs: number, env: NodeJS.ProcessEnv): Promise<RunResult> {
    return new Promise((resolve) => {
        const child = spawn(command, args, { cwd, env, stdio: ["ignore", "pipe", "pipe"], detached: true });
        let output = "";
        let timedOut = false;
        const append = (chunk: Buffer): void => {
            if (output.length < MAX_OUTPUT_BYTES) output += chunk.toString("utf8");
        };
        child.stdout.on("data", append);
        child.stderr.on("data", append);
        const timer = setTimeout(() => {
            timedOut = true;
            try {
                process.kill(-child.pid!, "SIGKILL"); // the whole process group (em++ runs clang and wasm-ld)
            } catch {
                child.kill("SIGKILL");
            }
        }, timeoutMs);
        child.on("error", (error) => {
            clearTimeout(timer);
            resolve({ code: -1, output: output + String(error), timedOut });
        });
        child.on("close", (code) => {
            clearTimeout(timer);
            resolve({ code, output, timedOut });
        });
    });
}

function sha256(...parts: Array<string | Buffer>): string {
    const hash = createHash("sha256");
    for (const part of parts) {
        hash.update(part);
        hash.update("\0");
    }
    return hash.digest("hex");
}

export class GameCompiler {
    private readonly allowed: Set<string>;
    private includeArgs: string[];
    private readonly emxx: string;
    private readonly cxxfilt: string;
    private readonly env: NodeJS.ProcessEnv;
    private readonly compileFlags: string[];
    private readonly linkFlags: string[];
    private toolchainId = "";

    constructor(private readonly settings: CompilerSettings) {
        this.allowed = loadAllowedImports(path.join(settings.sdkDir, "module-imports.txt"));
        const flags = loadModuleFlags(settings.sdkDir);
        this.compileFlags = [...flags.compile, ...EXTRA_COMPILE_FLAGS];
        this.linkFlags = [...flags.link, exportFlag(flags)];
        this.emxx = path.join(settings.emsdkDir, "upstream", "emscripten", "em++");
        this.cxxfilt = path.join(settings.emsdkDir, "upstream", "bin", "llvm-cxxfilt");
        const sysroot = path.join(settings.emsdkDir, "upstream", "emscripten", "cache", "sysroot", "include");
        const clangRoot = path.join(settings.emsdkDir, "upstream", "lib", "clang");
        const clangVersion = existsSync(clangRoot) ? readdirSync(clangRoot).sort().pop() : undefined;
        this.includeArgs = [
            "-isystem", path.join(sysroot, "compat"),
            "-isystem", path.join(sysroot, "c++", "v1"),
            ...(clangVersion ? ["-isystem", path.join(clangRoot, clangVersion, "include")] : []),
            "-isystem", sysroot,
            "-isystem", path.join(settings.sdkDir, "include"),
        ];
        const toolPath = `${path.join(settings.emsdkDir, "upstream", "emscripten")}${path.delimiter}${path.join(settings.emsdkDir, "upstream", "bin")}`;
        if (settings.mode === "local") {
            this.env = { ...process.env, PATH: `${toolPath}${path.delimiter}${process.env["PATH"] ?? ""}`, EMSDK: settings.emsdkDir };
        } else {
            this.env = {
                PATH: `${toolPath}:/usr/bin:/bin`,
                HOME: settings.workRoot,
                TMPDIR: settings.workRoot,
                EMSDK: settings.emsdkDir,
                EM_FROZEN_CACHE: "1", // never try to build system libraries at request time
                EMCC_SKIP_SANITY_CHECK: "1",
                LANG: "C.UTF-8",
            };
            const node = process.env["EM_NODE_JS"] ?? process.execPath;
            this.env["EM_NODE_JS"] = node;
            // The toolchain's own location settings (the official image sets them), nothing else.
            for (const name of ["EM_CONFIG", "EM_CACHE"]) {
                const value = process.env[name];
                if (value) this.env[name] = value;
            }
        }
    }

    // Identifies the toolchain and the SDK in cache keys and in /healthz.
    async init(): Promise<string> {
        const version = await run(this.emxx, ["--version"], this.settings.workRoot, 60_000, this.env);
        if (version.code !== 0) throw new Error(`em++ is not usable: ${version.output.slice(0, 500)}`);
        // The system include directories exactly as em++ itself searches them (they depend on the cache
        // location), passed back explicitly because the compile runs with -nostdinc.
        const probe = await run(this.emxx, ["-std=c++20", "-E", "-v", "-x", "c++", "/dev/null", "-o", "/dev/null"], this.settings.workRoot, 60_000, this.env);
        const search = /#include <\.\.\.> search starts here:\n([\s\S]*?)\nEnd of search list/.exec(probe.output);
        if (search) {
            const dirs = search[1]!.split("\n").map((l) => l.trim()).filter((l) => l !== "" && !l.endsWith("/fakesdl"));
            this.includeArgs = [...dirs.flatMap((d) => ["-isystem", d]), "-isystem", path.join(this.settings.sdkDir, "include")];
        }
        const sdkHeaders = await this.hashDirectory(path.join(this.settings.sdkDir, "include"));
        this.toolchainId = sha256(this.settings.engineVersion ?? "", version.output.split("\n")[0] ?? "", sdkHeaders, this.compileFlags.join(" "), this.linkFlags.join(" "), this.includeArgs.join(" "));
        return version.output.split("\n")[0] ?? "";
    }

    get id(): string {
        return this.toolchainId;
    }

    async compile(files: SourceFile[], options: CompileOptions = {}): Promise<CompileResult> {
        const issues = validateFiles(files);
        if (issues.length > 0) {
            const diagnostics: Diagnostic[] = issues.map((issue) => ({ file: issue.file, line: issue.line, column: 0, severity: "error", message: issue.message }));
            return {
                ok: false,
                message: `${issues.length} problem${issues.length === 1 ? "" : "s"} in the sources`,
                log: issues.map((i) => `${i.file || "sources"}${i.line ? ":" + i.line : ""}: error: ${i.message}`).join("\n"),
                diagnostics, module: null, cachedUnits: 0, compiledUnits: 0,
            };
        }
        const jobDir = path.join(this.settings.workRoot, "job-" + randomBytes(8).toString("hex"));
        try {
            return await this.compileIn(jobDir, files, options.noCache === true);
        } finally {
            await rm(jobDir, { recursive: true, force: true });
        }
    }

    private async compileIn(jobDir: string, files: SourceFile[], noCache: boolean): Promise<CompileResult> {
        for (const file of files) {
            const target = path.join(jobDir, file.path);
            await mkdir(path.dirname(target), { recursive: true });
            await writeFile(target, file.content, "utf8");
        }
        const headers = files.filter((f) => !isTranslationUnit(f.path)).sort((a, b) => a.path.localeCompare(b.path));
        const headerHash = sha256(...headers.flatMap((h) => [h.path, h.content]));
        const units = files.filter((f) => isTranslationUnit(f.path)).sort((a, b) => a.path.localeCompare(b.path));
        let log = "";
        let cachedUnits = 0;
        let compiledUnits = 0;
        let failed = false;
        const objects: string[] = [];
        for (const unit of units) {
            const object = path.join(jobDir, "obj", unit.path.replace(/[/.]/g, "_") + ".o");
            await mkdir(path.dirname(object), { recursive: true });
            objects.push(object);
            const key = sha256(this.toolchainId, unit.path, unit.content, headerHash);
            const cached = path.join(this.settings.cacheDir, key.slice(0, 2), key + ".o");
            if (!noCache && (await this.exists(cached))) {
                await copyFile(cached, object);
                const now = new Date();
                await utimes(cached, now, now).catch(() => undefined); // recently used: kept by pruneCache
                cachedUnits++;
                continue;
            }
            const args = [...this.compileFlags, ...this.includeArgs, "-iquote", path.join(jobDir, "src"), "-c", path.join(jobDir, unit.path), "-o", object];
            const result = await run(this.emxx, args, jobDir, this.settings.compileTimeoutMs, this.env);
            compiledUnits++;
            if (result.output.trim() !== "") log += result.output.endsWith("\n") ? result.output : result.output + "\n";
            if (result.timedOut) {
                log += `${unit.path}: error: compiling took longer than ${Math.round(this.settings.compileTimeoutMs / 1000)} s\n`;
                failed = true;
                break;
            }
            if (result.code !== 0) {
                failed = true;
                continue; // report the errors of every file in one build
            }
            await this.store(object, cached);
        }
        const diagnostics = () => parseDiagnostics(log, jobDir, this.settings.sdkDir);
        const clean = () => cleanLog(log, jobDir, this.settings.sdkDir);
        if (failed) {
            const errors = diagnostics().filter((d) => d.severity === "error").length;
            return { ok: false, message: errors > 0 ? `${errors} error${errors === 1 ? "" : "s"}` : "compilation failed", log: clean(), diagnostics: diagnostics(), module: null, cachedUnits, compiledUnits };
        }
        const output = path.join(jobDir, "game.wasm");
        const link = await run(this.emxx, [...this.linkFlags, ...objects, "-o", output], jobDir, this.settings.linkTimeoutMs, this.env);
        if (link.output.trim() !== "") log += link.output;
        if (link.code !== 0 || link.timedOut) {
            return { ok: false, message: link.timedOut ? "linking took too long" : "linking failed", log: clean(), diagnostics: diagnostics(), module: null, cachedUnits, compiledUnits };
        }
        const module = await readFile(output);
        if (module.length > this.settings.maxModuleBytes) {
            return { ok: false, message: `the module is too large (${module.length} bytes, at most ${this.settings.maxModuleBytes})`, log: clean(), diagnostics: diagnostics(), module: null, cachedUnits, compiledUnits };
        }
        const info = readWasmInfo(module);
        const rejected = info.hasDylink ? disallowedImports(info, this.allowed) : [];
        if (!info.hasDylink || rejected.length > 0) {
            const lines: string[] = [];
            if (!info.hasDylink) lines.push("error: the linker did not produce a relocatable module");
            const names = await this.demangle(rejected.map((r) => r.name));
            rejected.forEach((item, i) => {
                const name = names[i] ?? item.name;
                lines.push(`error: uses '${name}' (${item.module}.${item.name}): ${importHint(name)}`);
            });
            log += lines.join("\n") + "\n";
            const extra: Diagnostic[] = lines.map((line) => ({ file: "", line: 0, column: 0, severity: "error", message: line.replace(/^error: /, "") }));
            return { ok: false, message: `the module uses ${rejected.length} function${rejected.length === 1 ? "" : "s"} the engine does not provide`, log: clean(), diagnostics: [...diagnostics(), ...extra], module: null, cachedUnits, compiledUnits };
        }
        return { ok: true, message: `built ${units.length} file${units.length === 1 ? "" : "s"} (${compiledUnits} compiled, ${cachedUnits} cached), ${module.length} bytes`, log: clean(), diagnostics: diagnostics(), module, cachedUnits, compiledUnits };
    }

    // Keeps the object cache below `maxBytes` by deleting the least recently used files.
    async pruneCache(maxBytes: number): Promise<number> {
        const entries: Array<{ file: string; size: number; time: number }> = [];
        let total = 0;
        let dirs: string[];
        try {
            dirs = await readdir(this.settings.cacheDir);
        } catch {
            return 0;
        }
        for (const dir of dirs) {
            const full = path.join(this.settings.cacheDir, dir);
            let names: string[];
            try {
                names = await readdir(full);
            } catch {
                continue;
            }
            for (const name of names) {
                const file = path.join(full, name);
                try {
                    const info = await stat(file);
                    if (!info.isFile()) continue;
                    if (name.endsWith(".tmp") && Date.now() - info.mtimeMs > 3600_000) {
                        await unlink(file); // left by an interrupted store
                        continue;
                    }
                    entries.push({ file, size: info.size, time: info.mtimeMs });
                    total += info.size;
                } catch {
                    // removed concurrently
                }
            }
        }
        entries.sort((a, b) => a.time - b.time);
        let removed = 0;
        for (const entry of entries) {
            if (total <= maxBytes) break;
            await unlink(entry.file).catch(() => undefined);
            total -= entry.size;
            removed++;
        }
        return removed;
    }

    private async demangle(names: string[]): Promise<string[]> {
        if (names.length === 0 || !existsSync(this.cxxfilt)) return names;
        const result = await run(this.cxxfilt, names, this.settings.workRoot, 10_000, this.env);
        const lines = result.output.split("\n");
        return names.map((name, i) => (result.code === 0 && lines[i] ? lines[i]! : name));
    }

    private async exists(file: string): Promise<boolean> {
        try {
            return (await stat(file)).isFile();
        } catch {
            return false;
        }
    }

    private async store(object: string, cached: string): Promise<void> {
        try {
            await mkdir(path.dirname(cached), { recursive: true });
            const temporary = `${cached}.${randomBytes(4).toString("hex")}.tmp`;
            await copyFile(object, temporary);
            await rename(temporary, cached);
        } catch {
            // The cache is an optimization: a full or read-only cache volume must not fail the build.
        }
    }

    private async hashDirectory(dir: string): Promise<string> {
        const hash = createHash("sha256");
        const walk = async (current: string): Promise<void> => {
            for (const entry of readdirSync(current, { withFileTypes: true }).sort((a, b) => a.name.localeCompare(b.name))) {
                const full = path.join(current, entry.name);
                if (entry.isDirectory()) {
                    await walk(full);
                } else {
                    hash.update(path.relative(dir, full));
                    hash.update(await readFile(full));
                }
            }
        };
        await walk(dir);
        return hash.digest("hex");
    }
}
