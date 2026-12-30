// Moving a project to another engine version (Architecture 16). The server hosts the engine builds in
// `hosted`; a project can only move to one of them. Upgrades within a compatible line are a metadata
// change; a breaking upgrade (other major, or other minor below 1.0) needs the user's confirmation and
// first keeps the latest save as the project's system save; moving to an older engine is refused, because
// files written by the newer engine may use formats the older one cannot read.

import type { Project } from "../domain.js";
import type { Store } from "../repositories/store.js";
import { HttpError, badRequest, notFound } from "./errors.js";
import type { ProjectService } from "./projectService.js";
import type { SaveService } from "./saveService.js";

interface Version {
    core: [number, number, number];
    pre: string; // pre-release tag ("" for a release), which orders before the release
}

export function parseVersion(text: string): Version | null {
    const match = /^(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?$/.exec(text.trim());
    return match ? { core: [Number(match[1]), Number(match[2]), Number(match[3])], pre: match[4] ?? "" } : null;
}

export function compareVersions(a: Version, b: Version): number {
    const core = a.core[0] - b.core[0] || a.core[1] - b.core[1] || a.core[2] - b.core[2];
    if (core !== 0 || a.pre === b.pre) return core;
    if (a.pre === "") return 1;
    if (b.pre === "") return -1;
    return a.pre < b.pre ? -1 : 1;
}

// SemVer: a new major breaks; below 1.0 a new minor breaks as well.
export function isBreaking(from: Version, to: Version): boolean {
    return from.core[0] !== to.core[0] || (from.core[0] === 0 && from.core[1] !== to.core[1]);
}

export type EngineChange = "same" | "upgrade" | "breaking-upgrade" | "downgrade";

export function classifyChange(from: string, to: string): EngineChange {
    const a = parseVersion(from);
    const b = parseVersion(to);
    if (!a || !b) return from === to ? "same" : "breaking-upgrade"; // unknown versions: ask before moving
    const order = compareVersions(a, b);
    if (order === 0) return "same";
    if (order > 0) return "downgrade";
    return isBreaking(a, b) ? "breaking-upgrade" : "upgrade";
}

export class EngineVersionService {
    private readonly versions: string[];

    constructor(
        private readonly store: Store,
        private readonly projects: ProjectService,
        private readonly saves: SaveService,
        hosted: string[],
    ) {
        // Newest first; the list never changes while the server runs.
        this.versions = [...new Set(hosted)].sort((x, y) => {
            const a = parseVersion(x);
            const b = parseVersion(y);
            return a && b ? compareVersions(b, a) : y.localeCompare(x);
        });
    }

    hosted(): string[] {
        return [...this.versions];
    }

    async change(userId: string, projectId: string, rawVersion: unknown, confirmed: boolean): Promise<Project> {
        const project = await this.projects.owned(userId, projectId);
        const target = typeof rawVersion === "string" ? rawVersion.trim() : "";
        if (target === "") throw badRequest("Choose an engine version.");
        if (!this.versions.includes(target)) {
            throw new HttpError(409, `Engine ${target} is not hosted on this server. Available: ${this.versions.join(", ")}.`, "engine_unavailable", {
                hosted: this.hosted(),
            });
        }
        const from = project.engineVersion;
        switch (classifyChange(from, target)) {
            case "same":
                throw new HttpError(409, `The project already uses engine ${target}.`, "engine_same");
            case "downgrade":
                throw new HttpError(
                    409,
                    `The project cannot be moved back from engine ${from} to ${target} automatically: files saved by ${from} ` +
                        `may use formats or SDK features that ${target} cannot read. Create a new project on ${target} and copy ` +
                        "the files you need into it.",
                    "engine_downgrade",
                );
            case "breaking-upgrade":
                if (!confirmed) {
                    throw new HttpError(
                        409,
                        `Engine ${target} is a breaking release after ${from}. Before the move the server keeps the latest save ` +
                            `as the project's system save (it replaces an older system save), so you can go back to it. Game code ` +
                            "that uses changed SDK functions may need edits. Move the project to the new engine?",
                        "engine_confirm",
                        { from, to: target },
                    );
                }
                await this.saves.keepLatestAsSystem(userId, projectId, `Before engine ${target}`);
                break;
            case "upgrade":
                break;
        }
        const updated = await this.store.projects.update(projectId, { engineVersion: target });
        if (!updated) throw notFound("Project");
        return updated;
    }
}
