// Periodic cleanup: expired sessions, grants and upload sessions, and blob garbage collection (mark & sweep
// through the database: a blob no save and no grant references, older than the grace period, is deleted
// from the database first and then from the disk; a crash in between leaves only an orphan file, which the
// next upload of the same content reuses).

import type { Store } from "../repositories/store.js";
import type { BlobStore } from "../storage/blobStore.js";

export interface MaintenanceReport {
    sessions: number;
    grants: number;
    uploads: number;
    blobs: number;
}

export class Maintenance {
    private timer: NodeJS.Timeout | null = null;
    private running = false;

    constructor(
        private readonly store: Store,
        private readonly files: BlobStore,
        private readonly log: (message: string) => void,
        private readonly graceMs = 60 * 60 * 1000,
        private readonly now: () => Date = () => new Date(),
    ) {}

    async run(): Promise<MaintenanceReport> {
        const now = this.now();
        const report: MaintenanceReport = { sessions: 0, grants: 0, uploads: 0, blobs: 0 };
        report.sessions = await this.store.sessions.deleteExpired(now);
        report.grants = await this.store.blobs.deleteExpiredGrants(now);
        for (const upload of await this.store.uploads.expired(now)) {
            await this.files.abortUpload(upload.id);
            await this.store.uploads.delete(upload.id);
            ++report.uploads;
        }
        const before = new Date(now.getTime() - this.graceMs);
        for (;;) {
            const removed = await this.files.lock.run(async () => {
                const batch = await this.store.blobs.unreferenced(before, 500);
                await this.store.blobs.delete(batch);
                for (const hash of batch) await this.files.delete(hash);
                return batch.length;
            });
            report.blobs += removed;
            if (removed < 500) break;
        }
        return report;
    }

    start(intervalMs: number): void {
        this.timer = setInterval(() => void this.tick(), intervalMs);
        this.timer.unref();
    }

    stop(): void {
        if (this.timer) clearInterval(this.timer);
        this.timer = null;
    }

    private async tick(): Promise<void> {
        if (this.running) return;
        this.running = true;
        try {
            const r = await this.run();
            if (r.sessions + r.grants + r.uploads + r.blobs > 0) {
                this.log(`maintenance: ${r.sessions} sessions, ${r.grants} grants, ${r.uploads} uploads, ${r.blobs} blobs removed`);
            }
        } catch (error) {
            this.log(`maintenance failed: ${(error as Error).message}`);
        } finally {
            this.running = false;
        }
    }
}
