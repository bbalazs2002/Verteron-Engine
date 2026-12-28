// Sessions: the cookie holds a random 256-bit token; the database holds its SHA-256, so a database leak
// does not hand out sessions. Sessions slide: a request in the second half of the lifetime extends it.
// The CSRF token is derived from the session token (HMAC), so it needs no storage and dies with the session.

import { createHash, createHmac, randomBytes, timingSafeEqual } from "node:crypto";

import type { Session, User } from "../domain.js";
import type { Store } from "../repositories/store.js";

export interface ActiveSession {
    session: Session;
    user: User;
    token: string;
    csrfToken: string;
}

const sha256 = (value: string): string => createHash("sha256").update(value).digest("hex");

export class SessionService {
    constructor(
        private readonly store: Store,
        private readonly lifetimeMs: number,
        private readonly csrfKey: Buffer,
        private readonly now: () => Date = () => new Date(),
    ) {}

    async create(userId: string): Promise<{ token: string; session: Session }> {
        const token = randomBytes(32).toString("base64url");
        const session = await this.store.sessions.create(userId, sha256(token), new Date(this.now().getTime() + this.lifetimeMs));
        return { token, session };
    }

    async resolve(token: string | undefined): Promise<ActiveSession | null> {
        if (!token || token.length > 128) return null;
        const session = await this.store.sessions.byTokenHash(sha256(token));
        if (!session) return null;
        const now = this.now();
        if (session.expiresAt <= now) {
            await this.store.sessions.delete(session.id);
            return null;
        }
        const user = await this.store.users.byId(session.userId);
        if (!user) return null;
        if (session.expiresAt.getTime() - now.getTime() < this.lifetimeMs / 2) {
            session.expiresAt = new Date(now.getTime() + this.lifetimeMs);
            await this.store.sessions.extend(session.id, session.expiresAt);
        }
        return { session, user, token, csrfToken: this.csrfFor(token) };
    }

    csrfFor(token: string): string {
        return createHmac("sha256", this.csrfKey).update(token).digest("base64url");
    }

    checkCsrf(token: string, presented: string | undefined): boolean {
        if (!presented) return false;
        const expected = Buffer.from(this.csrfFor(token));
        const actual = Buffer.from(presented);
        return expected.length === actual.length && timingSafeEqual(expected, actual);
    }

    async revoke(sessionId: string): Promise<void> {
        await this.store.sessions.delete(sessionId);
    }

    async revokeOthers(userId: string, keepSessionId: string): Promise<void> {
        await this.store.sessions.deleteForUser(userId, keepSessionId);
    }

    lifetimeSeconds(): number {
        return Math.floor(this.lifetimeMs / 1000);
    }
}
