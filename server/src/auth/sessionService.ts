// Sessions: the cookie holds a random 256-bit token; the database holds its SHA-256, so a database leak
// does not hand out sessions. Sessions slide: a request in the second half of the lifetime extends it.
// The CSRF token is derived from the session token (HMAC), so it needs no storage and dies with the session.
//
// Each session belongs to one of the sign-in service's. Once its last check is older than the service allows, the next
// request asks again; signing out anywhere on the device, or losing the access, ends it here too. While the service
// cannot be reached, the last good answer counts for a few more minutes, so that its update costs nobody a save.

import { createHash, createHmac, randomBytes, timingSafeEqual } from "node:crypto";

import type { Session, User } from "../domain.js";
import type { Store } from "../repositories/store.js";
import type { AccountService } from "./accountService.js";
import { type SessionCheck, type SignedIn, type SignInService, SignInUnavailableError } from "./signInService.js";

export interface ActiveSession {
    session: Session;
    user: User;
    token: string;
    csrfToken: string;
}

export const OUTAGE_GRACE_MS = 10 * 60 * 1000;

const sha256 = (value: string): string => createHash("sha256").update(value).digest("hex");

export class SessionService {
    private readonly checks = new Map<string, Promise<SessionCheck>>(); // one question at a time per session

    constructor(
        private readonly store: Store,
        private readonly accounts: AccountService,
        private readonly signIn: SignInService | null,
        private readonly lifetimeMs: number,
        private readonly csrfKey: Buffer,
        private readonly now: () => Date = () => new Date(),
    ) {}

    async create(userId: string, signedIn: SignedIn): Promise<{ token: string; session: Session }> {
        const token = randomBytes(32).toString("base64url");
        const now = this.now();
        const session = await this.store.sessions.create({
            userId,
            tokenHash: sha256(token),
            expiresAt: new Date(now.getTime() + this.lifetimeMs),
            authSid: signedIn.sid,
            checkedAt: now,
            checkAfterSeconds: signedIn.checkAfterSeconds,
        });
        return { token, session };
    }

    // Throws SignInUnavailableError when nobody can tell whether the session still holds; the session stays.
    async resolve(token: string | undefined): Promise<ActiveSession | null> {
        if (!token || token.length > 128) return null;
        const session = await this.store.sessions.byTokenHash(sha256(token));
        if (!session) return null;
        const now = this.now();
        if (session.expiresAt <= now || session.authSid === null) {
            await this.store.sessions.delete(session.id);
            return null;
        }
        let user = await this.store.users.byId(session.userId);
        if (!user) return null;
        if (now.getTime() - session.checkedAt.getTime() >= session.checkAfterSeconds * 1000) {
            const answer = await this.recheck(session, session.authSid);
            if (answer) {
                if (!answer.active) {
                    await this.store.sessions.delete(session.id);
                    return null;
                }
                session.checkedAt = now;
                session.checkAfterSeconds = answer.checkAfterSeconds;
                await this.store.sessions.checked(session.id, now, answer.checkAfterSeconds);
                user = await this.accounts.refresh(user, answer.user);
            }
        }
        if (session.expiresAt.getTime() - now.getTime() < this.lifetimeMs / 2) {
            session.expiresAt = new Date(now.getTime() + this.lifetimeMs);
            await this.store.sessions.extend(session.id, session.expiresAt);
        }
        return { session, user, token, csrfToken: this.csrfFor(token) };
    }

    // null: the service cannot be reached, but the last good answer still counts.
    private async recheck(session: Session, sid: string): Promise<SessionCheck | null> {
        try {
            if (!this.signIn) throw new SignInUnavailableError("the sign-in service is not configured");
            let running = this.checks.get(session.id);
            if (!running) {
                running = this.signIn.check(sid).finally(() => this.checks.delete(session.id));
                this.checks.set(session.id, running);
            }
            return await running;
        } catch (error) {
            if (!(error instanceof SignInUnavailableError)) throw error;
            const age = this.now().getTime() - session.checkedAt.getTime();
            if (age < session.checkAfterSeconds * 1000 + OUTAGE_GRACE_MS) return null;
            throw error;
        }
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

    // By the cookie's token, so that it works during an outage of the sign-in service too.
    async end(token: string | undefined): Promise<void> {
        const session = token && token.length <= 128 ? await this.store.sessions.byTokenHash(sha256(token)) : null;
        if (session) await this.store.sessions.delete(session.id);
    }

    lifetimeSeconds(): number {
        return Math.floor(this.lifetimeMs / 1000);
    }
}
