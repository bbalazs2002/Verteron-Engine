// The browser's half of the sign-in: between leaving for the sign-in service and coming back, a short-lived signed
// cookie holds the PKCE verifier and the page to open. Its name comes from `state`, so two tabs can sign in at the
// same time, and a callback that this browser did not start finds no cookie.

import { createHash, createHmac, randomBytes, timingSafeEqual } from "node:crypto";

export const FLOW_SECONDS = 600;

export interface StartedFlow {
    state: string;
    codeChallenge: string;
    cookie: { name: string; value: string };
}

export interface PendingFlow {
    codeVerifier: string;
    next: string;
}

const sha256 = (value: string): Buffer => createHash("sha256").update(value).digest();

export class SignInFlow {
    constructor(private readonly key: Buffer, private readonly now: () => Date = () => new Date()) {}

    start(next: string): StartedFlow {
        const state = this.newState();
        const codeVerifier = randomBytes(32).toString("base64url");
        const expires = this.now().getTime() + FLOW_SECONDS * 1000;
        const payload = Buffer.from(JSON.stringify({ v: codeVerifier, n: next, e: expires })).toString("base64url");
        return {
            state,
            codeChallenge: sha256(codeVerifier).toString("base64url"),
            cookie: { name: this.cookieName(state), value: `${payload}.${this.sign(state, payload)}` },
        };
    }

    newState(): string {
        return randomBytes(24).toString("base64url");
    }

    cookieName(state: string): string {
        return `vt_signin_${sha256(state).toString("hex").slice(0, 16)}`;
    }

    // What `start` stored for this state; null when the cookie is missing, changed or too old.
    resume(state: string, cookie: string | undefined): PendingFlow | null {
        const [payload, signature, ...rest] = (cookie ?? "").split(".");
        if (!payload || !signature || rest.length > 0) return null;
        const expected = Buffer.from(this.sign(state, payload));
        const actual = Buffer.from(signature);
        if (expected.length !== actual.length || !timingSafeEqual(expected, actual)) return null;
        const stored = JSON.parse(Buffer.from(payload, "base64url").toString("utf8")) as { v: string; n: string; e: number };
        return stored.e > this.now().getTime() ? { codeVerifier: stored.v, next: stored.n } : null;
    }

    private sign(state: string, payload: string): string {
        return createHmac("sha256", this.key).update(`sign-in\n${state}\n${payload}`).digest("base64url");
    }
}
