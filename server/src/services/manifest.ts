// Save manifests: validation and the canonical byte form (whose SHA-256 is the manifest's blob hash).

import { createHash } from "node:crypto";

import { HASH_PATTERN, type Manifest, type ManifestFile } from "../domain.js";
import { badRequest } from "./errors.js";
import { LIMITS } from "./limits.js";

// A project path: relative, "/" separated, no empty, "." or ".." segments, no control characters or
// backslashes (Windows separators would make two names for one file), case-sensitive.
export function isValidProjectPath(path: string): boolean {
    if (path.length === 0 || path.length > LIMITS.pathLength) return false;
    if (path.startsWith("/") || path.endsWith("/") || path.includes("\\")) return false;
    // eslint-disable-next-line no-control-regex
    if (/[\u0000-\u001f\u007f:*?"<>|]/.test(path)) return false;
    return path.split("/").every((segment) => segment.length > 0 && segment !== "." && segment !== ".." && segment.trim() === segment);
}

export function parseManifest(raw: unknown): Manifest {
    if (typeof raw !== "object" || raw === null) throw badRequest("The manifest must be an object.");
    const object = raw as { format?: unknown; files?: unknown };
    if (object.format !== 1) throw badRequest("Unsupported manifest format.");
    if (!Array.isArray(object.files)) throw badRequest("The manifest has no file list.");
    if (object.files.length > LIMITS.manifestFiles) throw badRequest(`At most ${LIMITS.manifestFiles} files per project.`);
    const seen = new Set<string>();
    const files: ManifestFile[] = [];
    for (const entry of object.files as unknown[]) {
        const file = entry as { path?: unknown; hash?: unknown; size?: unknown };
        if (typeof file.path !== "string" || !isValidProjectPath(file.path)) {
            throw badRequest(`Invalid file path: ${JSON.stringify(file.path)}`);
        }
        if (typeof file.hash !== "string" || !HASH_PATTERN.test(file.hash)) throw badRequest(`Invalid hash for ${file.path}`);
        if (typeof file.size !== "number" || !Number.isSafeInteger(file.size) || file.size < 0) {
            throw badRequest(`Invalid size for ${file.path}`);
        }
        if (seen.has(file.path)) throw badRequest(`Duplicate path: ${file.path}`);
        seen.add(file.path);
        files.push({ path: file.path, hash: file.hash, size: file.size });
    }
    files.sort((a, b) => (a.path < b.path ? -1 : a.path > b.path ? 1 : 0));
    return { format: 1, files };
}

export function canonicalManifest(manifest: Manifest): { bytes: Buffer; hash: string } {
    const bytes = Buffer.from(JSON.stringify({ format: manifest.format, files: manifest.files }), "utf8");
    return { bytes, hash: createHash("sha256").update(bytes).digest("hex") };
}
