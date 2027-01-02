// Domain records (Architecture 13.4). Timestamps are Date (timestamptz), hashes lowercase hex SHA-256.

export interface User {
    id: string;
    email: string; // shown only: people are identified by user_identities
    name: string;
    emailVerified: boolean;
    createdAt: Date;
    storageQuotaBytes: number;
}

export interface UserIdentity {
    id: string;
    userId: string;
    provider: string;
    subject: string;
    secretHash: string | null;
}

export interface Session {
    id: string;
    userId: string;
    tokenHash: string;
    createdAt: Date;
    expiresAt: Date;
    authSid: string | null; // the sign-in service's session; null: from before the central sign-in
    checkedAt: Date;        // the sign-in service's last answer
    checkAfterSeconds: number;
}

export interface Project {
    id: string;
    ownerId: string;
    name: string;
    engineVersion: string;
    createdAt: Date;
    updatedAt: Date;
}

export type SaveKind = "autosave" | "manual" | "system";

export interface ProjectSave {
    id: string;
    projectId: string;
    kind: SaveKind;
    label: string;
    manifestHash: string;
    engineVersion: string;
    sizeBytes: number; // total size of the files in the manifest
    createdAt: Date;
}

export interface UploadSession {
    id: string;
    userId: string;
    projectId: string;
    expectedHash: string;
    sizeBytes: number;
    receivedBytes: number;
    expiresAt: Date;
}

// The manifest of a save: every file of the project's working copy (stored as a blob itself).
export interface ManifestFile {
    path: string;
    hash: string;
    size: number;
}
export interface Manifest {
    format: 1;
    files: ManifestFile[];
}

export const HASH_PATTERN = /^[0-9a-f]{64}$/;
