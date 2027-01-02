// In-memory Store: unit tests and development without PostgreSQL. Same semantics as the PostgreSQL
// implementation (the shared contract tests check both).

import { randomUUID } from "node:crypto";

import type { Project, ProjectSave, Session, UploadSession, User, UserIdentity } from "../domain.js";
import {
    ConflictError,
    LimitError,
    type BlobRepository,
    type IdentityRepository,
    type NewSave,
    type NewSession,
    type ProjectRepository,
    type SaveRepository,
    type SessionRepository,
    type Store,
    type UploadRepository,
    type UserProfile,
    type UserRepository,
} from "./store.js";

class Tables {
    users = new Map<string, User>();
    identities = new Map<string, UserIdentity>();
    sessions = new Map<string, Session>();
    projects = new Map<string, Project>();
    saves = new Map<string, ProjectSave>();
    saveBlobs = new Map<string, Set<string>>(); // save id -> referenced hashes
    blobs = new Map<string, { size: number; createdAt: Date }>();
    grants = new Map<string, Date>(); // `${userId} ${hash}` -> expiry
    uploads = new Map<string, UploadSession>();
}

const copy = <T extends object>(value: T): T => ({ ...value });

class MemoryUsers implements UserRepository {
    constructor(private readonly t: Tables, private readonly now: () => Date) {}
    async create(email: string, storageQuotaBytes: number, profile?: Omit<UserProfile, "email">): Promise<User> {
        const user: User = {
            id: randomUUID(),
            email,
            name: profile?.name ?? "",
            emailVerified: profile?.emailVerified ?? false,
            createdAt: this.now(),
            storageQuotaBytes,
        };
        this.t.users.set(user.id, user);
        return copy(user);
    }
    async byId(id: string): Promise<User | null> {
        const user = this.t.users.get(id);
        return user ? copy(user) : null;
    }
    async updateProfile(id: string, { email, name, emailVerified }: UserProfile): Promise<void> {
        const user = this.t.users.get(id);
        if (user) Object.assign(user, { email, name, emailVerified });
    }
    async merge(fromId: string, intoId: string): Promise<void> {
        const from = this.t.users.get(fromId);
        const into = this.t.users.get(intoId);
        if (!from || !into || from === into) throw new Error("merge needs two existing users");
        for (const project of this.t.projects.values()) if (project.ownerId === fromId) project.ownerId = intoId;
        for (const upload of this.t.uploads.values()) if (upload.userId === fromId) upload.userId = intoId;
        into.storageQuotaBytes = Math.max(into.storageQuotaBytes, from.storageQuotaBytes);
        await this.delete(fromId);
    }
    async delete(id: string): Promise<void> {
        this.t.users.delete(id);
        for (const [key, identity] of this.t.identities) {
            if (identity.userId === id) this.t.identities.delete(key);
        }
        for (const [key, session] of this.t.sessions) {
            if (session.userId === id) this.t.sessions.delete(key);
        }
        for (const project of [...this.t.projects.values()]) {
            if (project.ownerId === id) await new MemoryProjects(this.t, this.now).delete(project.id);
        }
        for (const [key, upload] of this.t.uploads) {
            if (upload.userId === id) this.t.uploads.delete(key);
        }
        for (const key of [...this.t.grants.keys()]) {
            if (key.startsWith(`${id} `)) this.t.grants.delete(key);
        }
    }
}

class MemoryIdentities implements IdentityRepository {
    constructor(private readonly t: Tables) {}
    async create(userId: string, provider: string, subject: string, secretHash: string | null): Promise<UserIdentity> {
        if (await this.find(provider, subject)) {
            throw new ConflictError("identity already exists");
        }
        const identity: UserIdentity = { id: randomUUID(), userId, provider, subject, secretHash };
        this.t.identities.set(identity.id, identity);
        return copy(identity);
    }
    async find(provider: string, subject: string): Promise<UserIdentity | null> {
        for (const identity of this.t.identities.values()) {
            if (identity.provider === provider && identity.subject === subject) {
                return copy(identity);
            }
        }
        return null;
    }
    async listForUser(userId: string): Promise<UserIdentity[]> {
        return [...this.t.identities.values()].filter((i) => i.userId === userId).map(copy);
    }
    async listByProvider(provider: string): Promise<UserIdentity[]> {
        return [...this.t.identities.values()].filter((i) => i.provider === provider).map(copy);
    }
    async anyOf(provider: string): Promise<boolean> {
        return (await this.listByProvider(provider)).length > 0;
    }
}

class MemorySessions implements SessionRepository {
    constructor(private readonly t: Tables, private readonly now: () => Date) {}
    async create(values: NewSession): Promise<Session> {
        const session: Session = { ...values, id: randomUUID(), createdAt: this.now() };
        this.t.sessions.set(session.id, session);
        return copy(session);
    }
    async byTokenHash(tokenHash: string): Promise<Session | null> {
        for (const session of this.t.sessions.values()) {
            if (session.tokenHash === tokenHash) return copy(session);
        }
        return null;
    }
    async extend(id: string, expiresAt: Date): Promise<void> {
        const session = this.t.sessions.get(id);
        if (session) session.expiresAt = expiresAt;
    }
    async checked(id: string, at: Date, checkAfterSeconds: number): Promise<void> {
        const session = this.t.sessions.get(id);
        if (session) Object.assign(session, { checkedAt: at, checkAfterSeconds });
    }
    async delete(id: string): Promise<void> {
        this.t.sessions.delete(id);
    }
    async deleteExpired(now: Date): Promise<number> {
        let count = 0;
        for (const [key, session] of this.t.sessions) {
            if (session.expiresAt <= now) {
                this.t.sessions.delete(key);
                ++count;
            }
        }
        return count;
    }
}

class MemoryProjects implements ProjectRepository {
    constructor(private readonly t: Tables, private readonly now: () => Date) {}
    async create(ownerId: string, name: string, engineVersion: string): Promise<Project> {
        const at = this.now();
        const project: Project = { id: randomUUID(), ownerId, name, engineVersion, createdAt: at, updatedAt: at };
        this.t.projects.set(project.id, project);
        return copy(project);
    }
    async byId(id: string): Promise<Project | null> {
        const project = this.t.projects.get(id);
        return project ? copy(project) : null;
    }
    async listByOwner(ownerId: string): Promise<Project[]> {
        return [...this.t.projects.values()]
            .filter((p) => p.ownerId === ownerId)
            .sort((a, b) => b.updatedAt.getTime() - a.updatedAt.getTime())
            .map(copy);
    }
    async update(id: string, changes: { name?: string; engineVersion?: string }): Promise<Project | null> {
        const project = this.t.projects.get(id);
        if (!project) return null;
        if (changes.name !== undefined) project.name = changes.name;
        if (changes.engineVersion !== undefined) project.engineVersion = changes.engineVersion;
        project.updatedAt = this.now();
        return copy(project);
    }
    async touch(id: string, at: Date): Promise<void> {
        const project = this.t.projects.get(id);
        if (project) project.updatedAt = at;
    }
    async delete(id: string): Promise<void> {
        this.t.projects.delete(id);
        for (const [key, save] of this.t.saves) {
            if (save.projectId === id) {
                this.t.saves.delete(key);
                this.t.saveBlobs.delete(key);
            }
        }
        for (const [key, upload] of this.t.uploads) {
            if (upload.projectId === id) this.t.uploads.delete(key);
        }
    }
}

class MemorySaves implements SaveRepository {
    constructor(private readonly t: Tables, private readonly now: () => Date) {}
    async list(projectId: string): Promise<ProjectSave[]> {
        return [...this.t.saves.values()]
            .filter((s) => s.projectId === projectId)
            .sort((a, b) => b.createdAt.getTime() - a.createdAt.getTime())
            .map(copy);
    }
    async byId(id: string): Promise<ProjectSave | null> {
        const save = this.t.saves.get(id);
        return save ? copy(save) : null;
    }
    async insert(save: NewSave, manualLimit: number): Promise<ProjectSave> {
        const existing = await this.list(save.projectId);
        if (save.kind === "manual") {
            if (existing.filter((s) => s.kind === "manual").length >= manualLimit) {
                throw new LimitError(`at most ${manualLimit} manual saves per project`);
            }
        } else {
            for (const old of existing.filter((s) => s.kind === save.kind)) {
                await this.delete(old.id);
            }
        }
        const record: ProjectSave = {
            id: randomUUID(),
            projectId: save.projectId,
            kind: save.kind,
            label: save.label,
            manifestHash: save.manifestHash,
            engineVersion: save.engineVersion,
            sizeBytes: save.sizeBytes,
            createdAt: this.now(),
        };
        this.t.saves.set(record.id, record);
        this.t.saveBlobs.set(record.id, new Set(save.blobHashes));
        return copy(record);
    }
    async delete(id: string): Promise<void> {
        this.t.saves.delete(id);
        this.t.saveBlobs.delete(id);
    }
}

class MemoryBlobs implements BlobRepository {
    constructor(private readonly t: Tables, private readonly now: () => Date) {}
    async register(hash: string, sizeBytes: number): Promise<void> {
        if (!this.t.blobs.has(hash)) this.t.blobs.set(hash, { size: sizeBytes, createdAt: this.now() });
    }
    async existing(hashes: string[]): Promise<Set<string>> {
        return new Set(hashes.filter((h) => this.t.blobs.has(h)));
    }
    async sizes(hashes: string[]): Promise<Map<string, number>> {
        const result = new Map<string, number>();
        for (const hash of hashes) {
            const blob = this.t.blobs.get(hash);
            if (blob) result.set(hash, blob.size);
        }
        return result;
    }
    async usageForUser(userId: string): Promise<number> {
        const hashes = new Set<string>();
        for (const save of this.t.saves.values()) {
            const project = this.t.projects.get(save.projectId);
            if (project?.ownerId !== userId) continue;
            for (const hash of this.t.saveBlobs.get(save.id) ?? []) hashes.add(hash);
        }
        let total = 0;
        for (const hash of hashes) total += this.t.blobs.get(hash)?.size ?? 0;
        return total;
    }
    async grant(userId: string, hashes: string[], expiresAt: Date): Promise<void> {
        for (const hash of hashes) {
            const key = `${userId} ${hash}`;
            const current = this.t.grants.get(key);
            if (!current || current < expiresAt) this.t.grants.set(key, expiresAt);
        }
    }
    async accessible(userId: string, hashes: string[], now: Date): Promise<Set<string>> {
        const result = new Set<string>();
        const owned = new Set<string>();
        for (const [saveId, set] of this.t.saveBlobs) {
            const save = this.t.saves.get(saveId);
            if (save && this.t.projects.get(save.projectId)?.ownerId === userId) for (const hash of set) owned.add(hash);
        }
        for (const hash of hashes) {
            const expiry = this.t.grants.get(`${userId} ${hash}`);
            if ((expiry && expiry > now) || owned.has(hash)) result.add(hash);
        }
        return result;
    }
    async inUserSaves(userId: string, hashes: string[]): Promise<Set<string>> {
        const wanted = new Set(hashes);
        const result = new Set<string>();
        for (const [saveId, set] of this.t.saveBlobs) {
            const save = this.t.saves.get(saveId);
            if (!save || this.t.projects.get(save.projectId)?.ownerId !== userId) continue;
            for (const hash of set) if (wanted.has(hash)) result.add(hash);
        }
        return result;
    }
    async referencedByProject(projectId: string, hash: string): Promise<boolean> {
        for (const [saveId, set] of this.t.saveBlobs) {
            if (this.t.saves.get(saveId)?.projectId === projectId && set.has(hash)) return true;
        }
        return false;
    }
    async deleteExpiredGrants(now: Date): Promise<number> {
        let count = 0;
        for (const [key, expiry] of this.t.grants) {
            if (expiry <= now) {
                this.t.grants.delete(key);
                ++count;
            }
        }
        return count;
    }
    async unreferenced(before: Date, limit: number): Promise<string[]> {
        const referenced = new Set<string>();
        for (const set of this.t.saveBlobs.values()) for (const hash of set) referenced.add(hash);
        for (const key of this.t.grants.keys()) referenced.add(key.slice(key.indexOf(" ") + 1));
        const result: string[] = [];
        for (const [hash, blob] of this.t.blobs) {
            if (!referenced.has(hash) && blob.createdAt < before) result.push(hash);
            if (result.length >= limit) break;
        }
        return result;
    }
    async delete(hashes: string[]): Promise<void> {
        for (const hash of hashes) this.t.blobs.delete(hash);
    }
}

class MemoryUploads implements UploadRepository {
    constructor(private readonly t: Tables) {}
    async create(upload: Omit<UploadSession, "id" | "receivedBytes">): Promise<UploadSession> {
        const record: UploadSession = { ...upload, id: randomUUID(), receivedBytes: 0 };
        this.t.uploads.set(record.id, record);
        return copy(record);
    }
    async byId(id: string): Promise<UploadSession | null> {
        const upload = this.t.uploads.get(id);
        return upload ? copy(upload) : null;
    }
    async setReceived(id: string, receivedBytes: number): Promise<void> {
        const upload = this.t.uploads.get(id);
        if (upload) upload.receivedBytes = receivedBytes;
    }
    async delete(id: string): Promise<void> {
        this.t.uploads.delete(id);
    }
    async expired(now: Date): Promise<UploadSession[]> {
        return [...this.t.uploads.values()].filter((u) => u.expiresAt <= now).map(copy);
    }
    async pendingHashes(): Promise<Set<string>> {
        return new Set([...this.t.uploads.values()].map((u) => u.expectedHash));
    }
}

export function createMemoryStore(now: () => Date = () => new Date()): Store {
    const t = new Tables();
    return {
        users: new MemoryUsers(t, now),
        identities: new MemoryIdentities(t),
        sessions: new MemorySessions(t, now),
        projects: new MemoryProjects(t, now),
        saves: new MemorySaves(t, now),
        blobs: new MemoryBlobs(t, now),
        uploads: new MemoryUploads(t),
        close: async () => {},
    };
}
