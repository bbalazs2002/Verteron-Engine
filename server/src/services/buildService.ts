// Game code builds (Architecture 11.3). The editor sends a project's sources; the app service queues the
// build, hands it to the compiler service (one at a time) and keeps the result for a few minutes, during
// which the editor polls for it and downloads the module into its working copy (build/game.wasm), where
// saves pick it up like any other project file.
//
// Builds are transient and kept in memory: one app container serves the installation, and a build lost to
// a restart is simply requested again (the editor reports it). Per project there is at most one waiting
// build: a newer request replaces the sources of the waiting one, so saving several files in a row compiles
// once. A forced build (Force rebuild) asks the compiler service to compile every file again instead of
// taking objects from its cache.

import { randomUUID } from "node:crypto";

import type { ProjectService } from "./projectService.js";
import { HttpError, badRequest, notFound } from "./errors.js";

export type BuildState = "queued" | "running" | "succeeded" | "failed" | "unavailable";

export interface BuildSource {
    path: string;
    content: string;
}

export interface BuildDiagnostic {
    file: string;
    line: number;
    column: number;
    severity: string;
    message: string;
}

export interface CompileOutcome {
    ok: boolean;
    message: string;
    log: string;
    diagnostics: BuildDiagnostic[];
    module: Buffer | null;
}

// The compiler service as the app service sees it (HTTP in production, a fake in tests).
export interface GameCompilerClient {
    compile(files: BuildSource[], options?: { noCache?: boolean }): Promise<CompileOutcome>;
}

export class CompilerBusyError extends Error {
    constructor() {
        super("the compiler service is busy");
        this.name = "CompilerBusyError";
    }
}

export interface Build {
    id: string;
    projectId: string;
    userId: string;
    state: BuildState;
    message: string;
    log: string;
    diagnostics: BuildDiagnostic[];
    module: Buffer | null;
    createdAt: number;
    finishedAt: number | null;
    files: BuildSource[];
    force: boolean; // compile without the object cache
}

export const BUILD_LIMITS = {
    maxFiles: 64,
    maxTotalBytes: 1024 * 1024,
    maxQueued: 32,          // waiting builds of the whole installation
    keepFinishedMs: 10 * 60_000,
    maxWaitMs: 25_000,      // long-poll
    busyRetries: 20,
    busyRetryDelayMs: 3_000,
} as const;

export class BuildService {
    private readonly builds = new Map<string, Build>();
    private readonly queue: string[] = [];
    private readonly waiters = new Map<string, Set<() => void>>();
    private working = false;
    private stopped = false;

    constructor(
        private readonly projects: ProjectService,
        private readonly compiler: GameCompilerClient | null,
        private readonly now: () => number = () => Date.now(),
        private readonly sleep: (ms: number) => Promise<void> = (ms) => new Promise((resolve) => setTimeout(resolve, ms)),
    ) {}

    get available(): boolean {
        return this.compiler !== null;
    }

    async request(userId: string, projectId: string, body: unknown): Promise<Build> {
        await this.projects.owned(userId, projectId);
        const files = parseSources(body);
        const force = (body as { force?: unknown }).force === true;
        this.sweep();
        if (!this.compiler) {
            const build = this.create(userId, projectId, files, force);
            this.finish(build, "unavailable", "This server has no compiler service; build the game code with the SDK and add build/game.wasm to the project.", "", [], null);
            return build;
        }
        const waiting = this.queue.map((id) => this.builds.get(id)!).find((b) => b.projectId === projectId);
        if (waiting) {
            waiting.files = files; // the newest sources win; one compile for a burst of saves
            waiting.force ||= force;
            return waiting;
        }
        if (this.queue.length >= BUILD_LIMITS.maxQueued) {
            throw new HttpError(429, "Too many builds are waiting; try again in a minute.", "build_queue_full");
        }
        const build = this.create(userId, projectId, files, force);
        this.queue.push(build.id);
        void this.work();
        return build;
    }

    get(userId: string, buildId: string): Build {
        const build = this.builds.get(buildId);
        if (!build || build.userId !== userId) throw notFound("Build");
        return build;
    }

    // Answers when the build's state differs from `known` or after `waitMs` (long-poll).
    async wait(userId: string, buildId: string, known: string | undefined, waitMs: number): Promise<Build> {
        const build = this.get(userId, buildId);
        if (known === undefined || build.state !== known || waitMs <= 0) return build;
        await new Promise<void>((resolve) => {
            const set = this.waiters.get(buildId) ?? new Set();
            const done = (): void => {
                clearTimeout(timer);
                set.delete(done);
                resolve();
            };
            const timer = setTimeout(done, Math.min(waitMs, BUILD_LIMITS.maxWaitMs));
            set.add(done);
            this.waiters.set(buildId, set);
        });
        return this.get(userId, buildId);
    }

    module(userId: string, buildId: string): Buffer {
        const build = this.get(userId, buildId);
        if (build.state !== "succeeded" || !build.module) throw notFound("Module");
        return build.module;
    }

    // Wakes every long-poll and stops taking new work (shutdown).
    stop(): void {
        this.stopped = true;
        for (const id of [...this.waiters.keys()]) this.notify(id);
    }

    private create(userId: string, projectId: string, files: BuildSource[], force: boolean): Build {
        const build: Build = {
            id: randomUUID(), projectId, userId, state: "queued", message: "Waiting for the compiler", log: "",
            diagnostics: [], module: null, createdAt: this.now(), finishedAt: null, files, force,
        };
        this.builds.set(build.id, build);
        return build;
    }

    private async work(): Promise<void> {
        if (this.working || !this.compiler) return;
        this.working = true;
        try {
            while (!this.stopped && this.queue.length > 0) {
                const build = this.builds.get(this.queue.shift()!);
                if (!build) continue;
                build.state = "running";
                build.message = "Compiling";
                this.notify(build.id);
                await this.run(build, this.compiler);
            }
        } finally {
            this.working = false;
        }
    }

    private async run(build: Build, compiler: GameCompilerClient): Promise<void> {
        const files = build.files;
        for (let attempt = 0; ; attempt++) {
            try {
                const outcome = await compiler.compile(files, { noCache: build.force });
                this.finish(build, outcome.ok ? "succeeded" : "failed", outcome.message, outcome.log, outcome.diagnostics, outcome.ok ? outcome.module : null);
                return;
            } catch (error) {
                if (error instanceof CompilerBusyError && attempt < BUILD_LIMITS.busyRetries && !this.stopped) {
                    await this.sleep(BUILD_LIMITS.busyRetryDelayMs);
                    continue;
                }
                const message = error instanceof CompilerBusyError ? "The compiler service stayed busy; try again later." : "The compiler service could not be reached; try again later.";
                this.finish(build, "failed", message, String((error as Error).message ?? error), [], null);
                return;
            }
        }
    }

    private finish(build: Build, state: BuildState, message: string, log: string, diagnostics: BuildDiagnostic[], module: Buffer | null): void {
        build.state = state;
        build.message = message;
        build.log = log;
        build.diagnostics = diagnostics;
        build.module = module;
        build.finishedAt = this.now();
        build.files = []; // the sources are no longer needed
        this.notify(build.id);
    }

    private notify(buildId: string): void {
        const set = this.waiters.get(buildId);
        if (!set) return;
        this.waiters.delete(buildId);
        for (const wake of [...set]) wake();
    }

    // Drops finished builds older than keepFinishedMs.
    sweep(): number {
        let removed = 0;
        const limit = this.now() - BUILD_LIMITS.keepFinishedMs;
        for (const [id, build] of this.builds) {
            if (build.finishedAt !== null && build.finishedAt < limit) {
                this.builds.delete(id);
                removed++;
            }
        }
        return removed;
    }
}

const SOURCE_PATH = /^src\/(?:[A-Za-z0-9_-][A-Za-z0-9_.-]*\/)*[A-Za-z0-9_-][A-Za-z0-9_.-]*\.(?:cpp|cc|cxx|h|hpp|hh|inl)$/;

// Shape and size checks; the compiler service applies the full source policy.
function parseSources(body: unknown): BuildSource[] {
    const files = (body as { files?: unknown } | null | undefined)?.files;
    if (!Array.isArray(files)) throw badRequest("Send {files: [{path, content}]}.");
    if (files.length === 0) throw badRequest("The project has no source files under src/.");
    if (files.length > BUILD_LIMITS.maxFiles) throw badRequest(`At most ${BUILD_LIMITS.maxFiles} source files.`);
    let total = 0;
    const result: BuildSource[] = [];
    for (const item of files) {
        const { path, content } = (item ?? {}) as { path?: unknown; content?: unknown };
        if (typeof path !== "string" || typeof content !== "string") throw badRequest("Each file needs a path and a content string.");
        if (!SOURCE_PATH.test(path) || path.includes("..")) throw badRequest(`Not a source file name: ${path.slice(0, 160)}`);
        total += Buffer.byteLength(content, "utf8");
        if (total > BUILD_LIMITS.maxTotalBytes) throw new HttpError(413, `The sources are larger than ${BUILD_LIMITS.maxTotalBytes} bytes.`, "too_large");
        result.push({ path, content });
    }
    return result;
}

export const buildJson = (build: Build) => ({
    id: build.id,
    state: build.state,
    message: build.message,
    log: build.log,
    diagnostics: build.diagnostics,
    moduleSize: build.module ? build.module.length : 0,
});
