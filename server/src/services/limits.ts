// Size limits of the persistence API (tunable here; the client reads them from /api/limits).

export const LIMITS = {
    projectNameLength: 80,
    projectsPerUser: 100,
    directBlobBytes: 8 * 1024 * 1024,   // PUT /api/projects/:id/blobs/:hash
    maxBlobBytes: 512 * 1024 * 1024,    // chunked uploads
    chunkBytes: 4 * 1024 * 1024,
    manifestFiles: 20_000,
    pathLength: 400,
    saveLabelLength: 120,
    grantHours: 24,                     // how long an upload stays referencable (and protected from GC) before a save
    uploadHours: 24,                    // unfinished upload sessions expire
} as const;
