// Persistence interfaces (Repository pattern). Two implementations: PostgreSQL (production) and memory
// (unit tests, development without a database). The contract tests run against both.

import type { Project, ProjectSave, SaveKind, Session, UploadSession, User, UserIdentity } from "../domain.js";

export interface NewSave {
    projectId: string;
    kind: SaveKind;
    label: string;
    manifestHash: string;
    engineVersion: string;
    sizeBytes: number;
    blobHashes: string[]; // every blob the save references (manifest included): GC roots
}

export interface UserProfile {
    email: string;
    name: string;
    emailVerified: boolean;
}

export type NewSession = Omit<Session, "id" | "createdAt">;

export interface UserRepository {
    create(email: string, storageQuotaBytes: number, profile?: Omit<UserProfile, "email">): Promise<User>;
    byId(id: string): Promise<User | null>;
    updateProfile(id: string, profile: UserProfile): Promise<void>;
    // Moves the projects and running uploads of `fromId` to `intoId`, keeps the larger quota and deletes `fromId`.
    merge(fromId: string, intoId: string): Promise<void>;
    delete(id: string): Promise<void>;
}

export interface IdentityRepository {
    create(userId: string, provider: string, subject: string, secretHash: string | null): Promise<UserIdentity>;
    find(provider: string, subject: string): Promise<UserIdentity | null>;
    listForUser(userId: string): Promise<UserIdentity[]>;
    listByProvider(provider: string): Promise<UserIdentity[]>;
    anyOf(provider: string): Promise<boolean>;
}

export interface SessionRepository {
    create(session: NewSession): Promise<Session>;
    byTokenHash(tokenHash: string): Promise<Session | null>;
    extend(id: string, expiresAt: Date): Promise<void>;
    checked(id: string, at: Date, checkAfterSeconds: number): Promise<void>;
    delete(id: string): Promise<void>;
    deleteExpired(now: Date): Promise<number>;
}

export interface ProjectRepository {
    create(ownerId: string, name: string, engineVersion: string): Promise<Project>;
    byId(id: string): Promise<Project | null>;
    listByOwner(ownerId: string): Promise<Project[]>;
    update(id: string, changes: { name?: string; engineVersion?: string }): Promise<Project | null>;
    touch(id: string, at: Date): Promise<void>;
    delete(id: string): Promise<void>;
}

export interface SaveRepository {
    list(projectId: string): Promise<ProjectSave[]>;
    byId(id: string): Promise<ProjectSave | null>;
    // Inserts a save; for kind "autosave" or "system" it replaces the existing one of that kind
    // atomically. Manual saves fail with LimitError when `manualLimit` is reached.
    insert(save: NewSave, manualLimit: number): Promise<ProjectSave>;
    delete(id: string): Promise<void>;
}

export interface BlobRepository {
    // Registers a stored blob (idempotent).
    register(hash: string, sizeBytes: number): Promise<void>;
    // Which of `hashes` are known.
    existing(hashes: string[]): Promise<Set<string>>;
    sizes(hashes: string[]): Promise<Map<string, number>>;
    // Bytes referenced by the user's saves (distinct blobs): quota accounting.
    usageForUser(userId: string): Promise<number>;
    // Records that the user uploaded these blobs (proof of possession) until `expiresAt` (extends it).
    grant(userId: string, hashes: string[], expiresAt: Date): Promise<void>;
    // Which of `hashes` the user may reference: granted (not expired) or used by one of their saves.
    accessible(userId: string, hashes: string[], now: Date): Promise<Set<string>>;
    // Which of `hashes` one of the user's saves references (already counted in the quota).
    inUserSaves(userId: string, hashes: string[]): Promise<Set<string>>;
    // Whether a save of the project references the blob (downloads are checked per project).
    referencedByProject(projectId: string, hash: string): Promise<boolean>;
    deleteExpiredGrants(now: Date): Promise<number>;
    // Blobs older than `before` that no save and no grant references: garbage.
    unreferenced(before: Date, limit: number): Promise<string[]>;
    delete(hashes: string[]): Promise<void>;
}

export interface UploadRepository {
    create(upload: Omit<UploadSession, "id" | "receivedBytes">): Promise<UploadSession>;
    byId(id: string): Promise<UploadSession | null>;
    setReceived(id: string, receivedBytes: number): Promise<void>;
    delete(id: string): Promise<void>;
    expired(now: Date): Promise<UploadSession[]>;
    // Hashes of blobs being uploaded (protected from GC).
    pendingHashes(): Promise<Set<string>>;
}

export interface Store {
    users: UserRepository;
    identities: IdentityRepository;
    sessions: SessionRepository;
    projects: ProjectRepository;
    saves: SaveRepository;
    blobs: BlobRepository;
    uploads: UploadRepository;
    close(): Promise<void>;
}

export class LimitError extends Error {
    constructor(message: string) {
        super(message);
        this.name = "LimitError";
    }
}

export class ConflictError extends Error {
    constructor(message: string) {
        super(message);
        this.name = "ConflictError";
    }
}
