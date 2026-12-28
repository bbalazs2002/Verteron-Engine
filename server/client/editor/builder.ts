// Game code builds from the editor page (Architecture 11.3): sends the working copy's sources (src/) to
// the app service, follows the build with long-polls, writes the module into the working copy as
// build/game.wasm and reports through bridge events:
//   {type: "build", state: queued|running|succeeded|failed|unavailable, message, log, diagnostics}
// followed, on success, by files_changed for build/game.wasm (the editor reloads the module from there).
// One build at a time per page; a request during a build runs once more afterwards with the newest sources.

import { Api, ApiError } from "./api.js";
import type { Emit } from "./types.js";
import type { WorkingCopy } from "./workingCopy.js";

interface BuildJson {
    id: string;
    state: string;
    message: string;
    log: string;
    diagnostics: unknown[];
    moduleSize: number;
}

export const MODULE_PATH = "build/game.wasm";
const SOURCE = /^src\/.+\.(?:cpp|cc|cxx|h|hpp|hh|inl)$/;
const FINISHED = new Set(["succeeded", "failed", "unavailable"]);

export class GameBuilder {
    private running = false;
    private again = false;

    constructor(
        private readonly api: Api,
        private readonly projectId: string,
        private readonly copy: WorkingCopy,
        private readonly emit: Emit,
        private readonly filesChanged: (paths: string[]) => void,
    ) {}

    request(): void {
        if (this.running) {
            this.again = true;
            this.emit({ type: "build", state: "queued", message: "Build queued after the current one" });
            return;
        }
        void this.run();
    }

    private async run(): Promise<void> {
        this.running = true;
        try {
            do {
                this.again = false;
                await this.buildOnce();
            } while (this.again);
        } finally {
            this.running = false;
        }
    }

    private async buildOnce(): Promise<void> {
        const decoder = new TextDecoder("utf-8", { fatal: false });
        const files = this.copy.list()
            .filter((f) => SOURCE.test(f.path))
            .map((f) => ({ path: f.path, content: decoder.decode(this.copy.read(f.path)) }));
        if (files.length === 0) {
            this.emit({ type: "build", state: "failed", message: "No game code: add .cpp files under src/", log: "", diagnostics: [] });
            return;
        }
        try {
            let build = await this.api.json<BuildJson>("POST", `/projects/${this.projectId}/builds`, { files });
            this.report(build);
            while (!FINISHED.has(build.state)) {
                build = await this.api.json<BuildJson>("GET", `/builds/${build.id}?state=${encodeURIComponent(build.state)}`);
                this.report(build);
            }
            if (build.state === "succeeded") {
                const module = await this.api.bytes(`/builds/${build.id}/module`);
                this.copy.write(MODULE_PATH, module);
                this.filesChanged([MODULE_PATH]);
            }
        } catch (error) {
            const e = error instanceof ApiError ? error : new ApiError(0, (error as Error).message, "error");
            const message = e.status === 404 ? "The build was lost (the server restarted); build again" : e.message;
            this.emit({ type: "build", state: "failed", message, log: "", diagnostics: [] });
        }
    }

    private last = "";

    private report(build: BuildJson): void {
        const key = `${build.id}:${build.state}`;
        if (key === this.last) return; // a long-poll that timed out without a change
        this.last = key;
        this.emit({
            type: "build",
            state: build.state,
            message: build.message,
            log: FINISHED.has(build.state) ? build.log : "",
            diagnostics: FINISHED.has(build.state) ? build.diagnostics : [],
        });
    }
}
