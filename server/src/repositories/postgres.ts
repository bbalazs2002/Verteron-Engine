// PostgreSQL Store (production). Plain parameterized SQL through `pg`; one pool for the process.

import { randomUUID } from "node:crypto";

import pg from "pg";

import { transaction } from "../db/pool.js";

import type { Project, ProjectSave, SaveKind, Session, UploadSession, User, UserIdentity } from "../domain.js";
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

// bigint columns as numbers: sizes stay far below 2^53.
pg.types.setTypeParser(pg.types.builtins.INT8, (value: string) => Number.parseInt(value, 10));

type Row = Record<string, unknown>;

const UNIQUE_VIOLATION = "23505";
const isUniqueViolation = (error: unknown): boolean => (error as { code?: string }).code === UNIQUE_VIOLATION;

const toUser = (r: Row): User => ({
    id: r["id"] as string,
    email: r["email"] as string,
    name: r["name"] as string,
    emailVerified: r["email_verified"] as boolean,
    createdAt: r["created_at"] as Date,
    storageQuotaBytes: r["storage_quota_bytes"] as number,
});
const toIdentity = (r: Row): UserIdentity => ({
    id: r["id"] as string,
    userId: r["user_id"] as string,
    provider: r["provider"] as string,
    subject: r["subject"] as string,
    secretHash: (r["secret_hash"] as string | null) ?? null,
});
const toSession = (r: Row): Session => ({
    id: r["id"] as string,
    userId: r["user_id"] as string,
    tokenHash: r["token_hash"] as string,
    createdAt: r["created_at"] as Date,
    expiresAt: r["expires_at"] as Date,
    authSid: (r["auth_sid"] as string | null) ?? null,
    checkedAt: r["checked_at"] as Date,
    checkAfterSeconds: r["check_after_seconds"] as number,
});
const toProject = (r: Row): Project => ({
    id: r["id"] as string,
    ownerId: r["owner_id"] as string,
    name: r["name"] as string,
    engineVersion: r["engine_version"] as string,
    createdAt: r["created_at"] as Date,
    updatedAt: r["updated_at"] as Date,
});
const toSave = (r: Row): ProjectSave => ({
    id: r["id"] as string,
    projectId: r["project_id"] as string,
    kind: r["kind"] as SaveKind,
    label: r["label"] as string,
    manifestHash: r["manifest_hash"] as string,
    engineVersion: r["engine_version"] as string,
    sizeBytes: r["size_bytes"] as number,
    createdAt: r["created_at"] as Date,
});
const toUpload = (r: Row): UploadSession => ({
    id: r["id"] as string,
    userId: r["user_id"] as string,
    projectId: r["project_id"] as string,
    expectedHash: r["expected_hash"] as string,
    sizeBytes: r["size_bytes"] as number,
    receivedBytes: r["received_bytes"] as number,
    expiresAt: r["expires_at"] as Date,
});

class PgUsers implements UserRepository {
    constructor(private readonly db: pg.Pool) {}
    async create(email: string, storageQuotaBytes: number, profile?: Omit<UserProfile, "email">): Promise<User> {
        const { rows } = await this.db.query(
            "INSERT INTO users (id, email, storage_quota_bytes, name, email_verified) VALUES ($1, $2, $3, $4, $5) RETURNING *",
            [randomUUID(), email, storageQuotaBytes, profile?.name ?? "", profile?.emailVerified ?? false],
        );
        return toUser(rows[0]);
    }
    async byId(id: string): Promise<User | null> {
        const { rows } = await this.db.query("SELECT * FROM users WHERE id = $1", [id]);
        return rows[0] ? toUser(rows[0]) : null;
    }
    async updateProfile(id: string, { email, name, emailVerified }: UserProfile): Promise<void> {
        await this.db.query("UPDATE users SET email = $2, name = $3, email_verified = $4 WHERE id = $1", [id, email, name, emailVerified]);
    }
    async merge(fromId: string, intoId: string): Promise<void> {
        await transaction(this.db, async (client) => {
            const { rows } = await client.query<{ id: string; storage_quota_bytes: number }>(
                "SELECT id, storage_quota_bytes FROM users WHERE id = ANY($1) ORDER BY id FOR UPDATE",
                [[fromId, intoId]],
            );
            if (rows.length !== 2) throw new Error("merge needs two existing users");
            await client.query("UPDATE projects SET owner_id = $2 WHERE owner_id = $1", [fromId, intoId]);
            await client.query("UPDATE upload_sessions SET user_id = $2 WHERE user_id = $1", [fromId, intoId]);
            await client.query("UPDATE users SET storage_quota_bytes = $2 WHERE id = $1", [intoId, Math.max(...rows.map((r) => r.storage_quota_bytes))]);
            await client.query("DELETE FROM users WHERE id = $1", [fromId]);
        });
    }
    async delete(id: string): Promise<void> {
        await this.db.query("DELETE FROM users WHERE id = $1", [id]);
    }
}

class PgIdentities implements IdentityRepository {
    constructor(private readonly db: pg.Pool) {}
    async create(userId: string, provider: string, subject: string, secretHash: string | null): Promise<UserIdentity> {
        try {
            const { rows } = await this.db.query(
                "INSERT INTO user_identities (id, user_id, provider, subject, secret_hash) VALUES ($1, $2, $3, $4, $5) RETURNING *",
                [randomUUID(), userId, provider, subject, secretHash],
            );
            return toIdentity(rows[0]);
        } catch (error) {
            if (isUniqueViolation(error)) throw new ConflictError("identity already exists");
            throw error;
        }
    }
    async find(provider: string, subject: string): Promise<UserIdentity | null> {
        const { rows } = await this.db.query("SELECT * FROM user_identities WHERE provider = $1 AND subject = $2", [provider, subject]);
        return rows[0] ? toIdentity(rows[0]) : null;
    }
    async listForUser(userId: string): Promise<UserIdentity[]> {
        const { rows } = await this.db.query("SELECT * FROM user_identities WHERE user_id = $1", [userId]);
        return rows.map(toIdentity);
    }
    async listByProvider(provider: string): Promise<UserIdentity[]> {
        const { rows } = await this.db.query("SELECT * FROM user_identities WHERE provider = $1", [provider]);
        return rows.map(toIdentity);
    }
    async anyOf(provider: string): Promise<boolean> {
        const { rows } = await this.db.query("SELECT EXISTS (SELECT 1 FROM user_identities WHERE provider = $1) AS found", [provider]);
        return (rows[0] as Row)["found"] as boolean;
    }
}

class PgSessions implements SessionRepository {
    constructor(private readonly db: pg.Pool) {}
    async create(s: NewSession): Promise<Session> {
        const { rows } = await this.db.query(
            `INSERT INTO sessions (id, user_id, token_hash, expires_at, auth_sid, checked_at, check_after_seconds)
             VALUES ($1, $2, $3, $4, $5, $6, $7) RETURNING *`,
            [randomUUID(), s.userId, s.tokenHash, s.expiresAt, s.authSid, s.checkedAt, s.checkAfterSeconds],
        );
        return toSession(rows[0]);
    }
    async byTokenHash(tokenHash: string): Promise<Session | null> {
        const { rows } = await this.db.query("SELECT * FROM sessions WHERE token_hash = $1", [tokenHash]);
        return rows[0] ? toSession(rows[0]) : null;
    }
    async extend(id: string, expiresAt: Date): Promise<void> {
        await this.db.query("UPDATE sessions SET expires_at = $2 WHERE id = $1", [id, expiresAt]);
    }
    async checked(id: string, at: Date, checkAfterSeconds: number): Promise<void> {
        await this.db.query("UPDATE sessions SET checked_at = $2, check_after_seconds = $3 WHERE id = $1", [id, at, checkAfterSeconds]);
    }
    async delete(id: string): Promise<void> {
        await this.db.query("DELETE FROM sessions WHERE id = $1", [id]);
    }
    async deleteExpired(now: Date): Promise<number> {
        const result = await this.db.query("DELETE FROM sessions WHERE expires_at <= $1", [now]);
        return result.rowCount ?? 0;
    }
}

class PgProjects implements ProjectRepository {
    constructor(private readonly db: pg.Pool) {}
    async create(ownerId: string, name: string, engineVersion: string): Promise<Project> {
        const { rows } = await this.db.query(
            "INSERT INTO projects (id, owner_id, name, engine_version) VALUES ($1, $2, $3, $4) RETURNING *",
            [randomUUID(), ownerId, name, engineVersion],
        );
        return toProject(rows[0]);
    }
    async byId(id: string): Promise<Project | null> {
        const { rows } = await this.db.query("SELECT * FROM projects WHERE id = $1", [id]);
        return rows[0] ? toProject(rows[0]) : null;
    }
    async listByOwner(ownerId: string): Promise<Project[]> {
        const { rows } = await this.db.query("SELECT * FROM projects WHERE owner_id = $1 ORDER BY updated_at DESC", [ownerId]);
        return rows.map(toProject);
    }
    async update(id: string, changes: { name?: string; engineVersion?: string }): Promise<Project | null> {
        const { rows } = await this.db.query(
            `UPDATE projects SET name = COALESCE($2, name), engine_version = COALESCE($3, engine_version), updated_at = now()
             WHERE id = $1 RETURNING *`,
            [id, changes.name ?? null, changes.engineVersion ?? null],
        );
        return rows[0] ? toProject(rows[0]) : null;
    }
    async touch(id: string, at: Date): Promise<void> {
        await this.db.query("UPDATE projects SET updated_at = $2 WHERE id = $1", [id, at]);
    }
    async delete(id: string): Promise<void> {
        await this.db.query("DELETE FROM projects WHERE id = $1", [id]);
    }
}

class PgSaves implements SaveRepository {
    constructor(private readonly db: pg.Pool) {}
    async list(projectId: string): Promise<ProjectSave[]> {
        const { rows } = await this.db.query("SELECT * FROM project_saves WHERE project_id = $1 ORDER BY created_at DESC", [projectId]);
        return rows.map(toSave);
    }
    async byId(id: string): Promise<ProjectSave | null> {
        const { rows } = await this.db.query("SELECT * FROM project_saves WHERE id = $1", [id]);
        return rows[0] ? toSave(rows[0]) : null;
    }
    async insert(save: NewSave, manualLimit: number): Promise<ProjectSave> {
        return transaction(this.db, async (client) => {
            // Serializes saves of one project (limit check + replace).
            await client.query("SELECT id FROM projects WHERE id = $1 FOR UPDATE", [save.projectId]);
            if (save.kind === "manual") {
                const { rows } = await client.query<{ n: number }>(
                    "SELECT count(*)::int AS n FROM project_saves WHERE project_id = $1 AND kind = 'manual'",
                    [save.projectId],
                );
                if ((rows[0]?.n ?? 0) >= manualLimit) {
                    throw new LimitError(`at most ${manualLimit} manual saves per project`);
                }
            } else {
                await client.query("DELETE FROM project_saves WHERE project_id = $1 AND kind = $2", [save.projectId, save.kind]);
            }
            const { rows } = await client.query(
                `INSERT INTO project_saves (id, project_id, kind, label, manifest_hash, engine_version, size_bytes)
                 VALUES ($1, $2, $3, $4, $5, $6, $7) RETURNING *`,
                [randomUUID(), save.projectId, save.kind, save.label, save.manifestHash, save.engineVersion, save.sizeBytes],
            );
            const record = toSave(rows[0]);
            await client.query(
                "INSERT INTO save_blobs (save_id, blob_hash) SELECT $1, unnest($2::text[]) ON CONFLICT DO NOTHING",
                [record.id, [...new Set(save.blobHashes)]],
            );
            return record;
        });
    }
    async delete(id: string): Promise<void> {
        await this.db.query("DELETE FROM project_saves WHERE id = $1", [id]);
    }
}

class PgBlobs implements BlobRepository {
    constructor(private readonly db: pg.Pool) {}
    async register(hash: string, sizeBytes: number): Promise<void> {
        await this.db.query("INSERT INTO blobs (hash, size_bytes) VALUES ($1, $2) ON CONFLICT (hash) DO NOTHING", [hash, sizeBytes]);
    }
    async existing(hashes: string[]): Promise<Set<string>> {
        if (hashes.length === 0) return new Set();
        const { rows } = await this.db.query<{ hash: string }>("SELECT hash FROM blobs WHERE hash = ANY($1::text[])", [hashes]);
        return new Set(rows.map((r) => r.hash));
    }
    async sizes(hashes: string[]): Promise<Map<string, number>> {
        if (hashes.length === 0) return new Map();
        const { rows } = await this.db.query<{ hash: string; size_bytes: number }>(
            "SELECT hash, size_bytes FROM blobs WHERE hash = ANY($1::text[])",
            [hashes],
        );
        return new Map(rows.map((r) => [r.hash, r.size_bytes]));
    }
    async usageForUser(userId: string): Promise<number> {
        const { rows } = await this.db.query<{ total: number }>(
            `SELECT COALESCE(sum(b.size_bytes), 0)::bigint AS total FROM blobs b WHERE b.hash IN (
                 SELECT sb.blob_hash FROM save_blobs sb
                 JOIN project_saves s ON s.id = sb.save_id
                 JOIN projects p ON p.id = s.project_id
                 WHERE p.owner_id = $1)`,
            [userId],
        );
        return rows[0]?.total ?? 0;
    }
    async grant(userId: string, hashes: string[], expiresAt: Date): Promise<void> {
        if (hashes.length === 0) return;
        await this.db.query(
            `INSERT INTO blob_grants (user_id, blob_hash, expires_at) SELECT $1, unnest($2::text[]), $3
             ON CONFLICT (user_id, blob_hash) DO UPDATE SET expires_at = GREATEST(blob_grants.expires_at, EXCLUDED.expires_at)`,
            [userId, [...new Set(hashes)], expiresAt],
        );
    }
    async accessible(userId: string, hashes: string[], now: Date): Promise<Set<string>> {
        if (hashes.length === 0) return new Set();
        const { rows } = await this.db.query<{ hash: string }>(
            `SELECT h.hash FROM unnest($2::text[]) AS h(hash)
             WHERE EXISTS (SELECT 1 FROM blob_grants g WHERE g.user_id = $1 AND g.blob_hash = h.hash AND g.expires_at > $3)
                OR EXISTS (SELECT 1 FROM save_blobs sb JOIN project_saves s ON s.id = sb.save_id
                           JOIN projects p ON p.id = s.project_id WHERE p.owner_id = $1 AND sb.blob_hash = h.hash)`,
            [userId, hashes, now],
        );
        return new Set(rows.map((r) => r.hash));
    }
    async inUserSaves(userId: string, hashes: string[]): Promise<Set<string>> {
        if (hashes.length === 0) return new Set();
        const { rows } = await this.db.query<{ blob_hash: string }>(
            `SELECT DISTINCT sb.blob_hash FROM save_blobs sb JOIN project_saves s ON s.id = sb.save_id
             JOIN projects p ON p.id = s.project_id WHERE p.owner_id = $1 AND sb.blob_hash = ANY($2::text[])`,
            [userId, hashes],
        );
        return new Set(rows.map((r) => r.blob_hash));
    }
    async referencedByProject(projectId: string, hash: string): Promise<boolean> {
        const { rows } = await this.db.query(
            `SELECT 1 FROM save_blobs sb JOIN project_saves s ON s.id = sb.save_id
             WHERE s.project_id = $1 AND sb.blob_hash = $2 LIMIT 1`,
            [projectId, hash],
        );
        return rows.length > 0;
    }
    async deleteExpiredGrants(now: Date): Promise<number> {
        const result = await this.db.query("DELETE FROM blob_grants WHERE expires_at <= $1", [now]);
        return result.rowCount ?? 0;
    }
    async unreferenced(before: Date, limit: number): Promise<string[]> {
        const { rows } = await this.db.query<{ hash: string }>(
            `SELECT b.hash FROM blobs b
             WHERE b.created_at < $1
               AND NOT EXISTS (SELECT 1 FROM save_blobs sb WHERE sb.blob_hash = b.hash)
               AND NOT EXISTS (SELECT 1 FROM blob_grants g WHERE g.blob_hash = b.hash)
               AND NOT EXISTS (SELECT 1 FROM project_saves s WHERE s.manifest_hash = b.hash)
             LIMIT $2`,
            [before, limit],
        );
        return rows.map((r) => r.hash);
    }
    async delete(hashes: string[]): Promise<void> {
        if (hashes.length === 0) return;
        await this.db.query("DELETE FROM blobs WHERE hash = ANY($1::text[])", [hashes]);
    }
}

class PgUploads implements UploadRepository {
    constructor(private readonly db: pg.Pool) {}
    async create(upload: Omit<UploadSession, "id" | "receivedBytes">): Promise<UploadSession> {
        const { rows } = await this.db.query(
            `INSERT INTO upload_sessions (id, user_id, project_id, expected_hash, size_bytes, expires_at)
             VALUES ($1, $2, $3, $4, $5, $6) RETURNING *`,
            [randomUUID(), upload.userId, upload.projectId, upload.expectedHash, upload.sizeBytes, upload.expiresAt],
        );
        return toUpload(rows[0]);
    }
    async byId(id: string): Promise<UploadSession | null> {
        const { rows } = await this.db.query("SELECT * FROM upload_sessions WHERE id = $1", [id]);
        return rows[0] ? toUpload(rows[0]) : null;
    }
    async setReceived(id: string, receivedBytes: number): Promise<void> {
        await this.db.query("UPDATE upload_sessions SET received_bytes = $2 WHERE id = $1", [id, receivedBytes]);
    }
    async delete(id: string): Promise<void> {
        await this.db.query("DELETE FROM upload_sessions WHERE id = $1", [id]);
    }
    async expired(now: Date): Promise<UploadSession[]> {
        const { rows } = await this.db.query("SELECT * FROM upload_sessions WHERE expires_at <= $1", [now]);
        return rows.map(toUpload);
    }
    async pendingHashes(): Promise<Set<string>> {
        const { rows } = await this.db.query<{ expected_hash: string }>("SELECT expected_hash FROM upload_sessions");
        return new Set(rows.map((r) => r.expected_hash));
    }
}

export function createPostgresStore(pool: pg.Pool): Store {
    return {
        users: new PgUsers(pool),
        identities: new PgIdentities(pool),
        sessions: new PgSessions(pool),
        projects: new PgProjects(pool),
        saves: new PgSaves(pool),
        blobs: new PgBlobs(pool),
        uploads: new PgUploads(pool),
        close: () => pool.end(),
    };
}

export { createPool } from "../db/pool.js";
