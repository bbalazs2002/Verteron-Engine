// Projects and their ownership. Every project-scoped API call goes through `owned`, which answers 404 for
// projects of other users (their existence is not revealed).

import type { Project } from "../domain.js";
import type { Store } from "../repositories/store.js";
import { HttpError, badRequest, notFound } from "./errors.js";
import { LIMITS } from "./limits.js";

export function cleanProjectName(raw: unknown): string {
    const name = typeof raw === "string" ? raw.replace(/\s+/g, " ").trim() : "";
    if (name.length === 0) throw badRequest("The project needs a name.");
    if (name.length > LIMITS.projectNameLength) throw badRequest(`Use at most ${LIMITS.projectNameLength} characters.`);
    return name;
}

export class ProjectService {
    constructor(private readonly store: Store, private readonly engineVersion: string) {}

    list(userId: string): Promise<Project[]> {
        return this.store.projects.listByOwner(userId);
    }

    async create(userId: string, rawName: unknown): Promise<Project> {
        const name = cleanProjectName(rawName);
        if ((await this.store.projects.listByOwner(userId)).length >= LIMITS.projectsPerUser) {
            throw new HttpError(409, `At most ${LIMITS.projectsPerUser} projects per account.`, "limit");
        }
        return this.store.projects.create(userId, name, this.engineVersion);
    }

    async owned(userId: string, projectId: string): Promise<Project> {
        if (!/^[0-9a-f-]{36}$/i.test(projectId)) throw notFound("Project");
        const project = await this.store.projects.byId(projectId);
        if (!project || project.ownerId !== userId) throw notFound("Project");
        return project;
    }

    async rename(userId: string, projectId: string, rawName: unknown): Promise<Project> {
        await this.owned(userId, projectId);
        const project = await this.store.projects.update(projectId, { name: cleanProjectName(rawName) });
        if (!project) throw notFound("Project");
        return project;
    }

    async delete(userId: string, projectId: string): Promise<void> {
        await this.owned(userId, projectId);
        await this.store.projects.delete(projectId); // saves and uploads cascade; blobs go to the GC
    }
}
