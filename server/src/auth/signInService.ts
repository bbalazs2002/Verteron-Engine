// The Installer's `auth` module, as this service sees it (Architecture 13.2): a small authorization code flow with
// PKCE. People sign in there; this service only learns who they are and asks, about once a minute, whether that
// is still so. The contract: https://github.com/bbalazs2002/Installer, modules/auth/docs/client-contract.md.

import type { AuthConfig } from "../config.js";

export interface CentralUser {
    id: string; // stable; the only thing that identifies a person
    email: string;
    name: string;
    emailVerified: boolean; // false: the person changed the address, and nobody confirmed the new one
}

export interface SignedIn {
    sid: string; // the service's name for this application session; useless without the client secret
    user: CentralUser;
    checkAfterSeconds: number;
}

export type SessionCheck =
    | { active: true; user: CentralUser; checkAfterSeconds: number }
    | { active: false; reason: string };

export type AccountStatus = "active" | "disabled" | "unlinked" | "deleted" | "unknown";

// The service cannot be asked now (down, restarting, or it refuses this client): nothing is known about the person.
export class SignInUnavailableError extends Error {
    constructor(message: string) {
        super(message);
        this.name = "SignInUnavailableError";
    }
}

// The code was wrong, late or already used.
export class SignInRejectedError extends Error {
    constructor() {
        super("the sign-in service did not accept the code");
        this.name = "SignInRejectedError";
    }
}

export interface SignInService {
    readonly available: boolean;
    authorizeUrl(state: string, codeChallenge: string): string;
    // Signs the person out of the service on this device, then sends them back to the landing page.
    logoutUrl(state: string): string;
    profileUrl(): string;
    exchange(code: string, codeVerifier: string): Promise<SignedIn>;
    check(sid: string): Promise<SessionCheck>;
    accountStatus(ids: string[]): Promise<Map<string, AccountStatus>>;
}

const TIMEOUT_MS = 3000;
// After a failure nobody waits for the next time-out: the service is asked again only after a pause.
const PAUSE_DOWN_MS = 5_000;
// Five wrong secrets in a row lock the client for 15 minutes, so a refused secret is retried rarely.
const PAUSE_REFUSED_MS = 60_000;
const MAX_IDS = 100;

const text = (value: unknown): string => (typeof value === "string" ? value : "");

function parseUser(raw: unknown): CentralUser {
    const user = (raw ?? {}) as Record<string, unknown>;
    const id = text(user["id"]);
    if (id === "") throw new SignInUnavailableError("the sign-in service sent an answer without a user");
    return { id, email: text(user["email"]), name: text(user["name"]), emailVerified: user["emailVerified"] === true };
}

const parseCheckAfter = (raw: unknown): number => (typeof raw === "number" && raw >= 1 ? Math.min(raw, 3600) : 60);

export class HttpSignInService implements SignInService {
    private pausedUntil = 0;

    constructor(
        private readonly config: AuthConfig,
        private readonly log: (message: string) => void = () => {},
        private readonly now: () => Date = () => new Date(),
    ) {}

    get available(): boolean {
        return this.now().getTime() >= this.pausedUntil;
    }

    authorizeUrl(state: string, codeChallenge: string): string {
        return this.page("/authorize", {
            client_id: this.config.clientId,
            redirect_uri: this.config.redirectUri,
            state,
            code_challenge: codeChallenge,
            code_challenge_method: "S256",
        });
    }

    logoutUrl(state: string): string {
        return this.page("/logout", { client_id: this.config.clientId, redirect_uri: this.config.homeUrl, state });
    }

    profileUrl(): string {
        return this.page("/profile", { client_id: this.config.clientId });
    }

    async exchange(code: string, codeVerifier: string): Promise<SignedIn> {
        const { status, body } = await this.post("/api/v1/token", {
            code,
            code_verifier: codeVerifier,
            redirect_uri: this.config.redirectUri,
        });
        if (status === 400) throw new SignInRejectedError();
        const sid = text(body["sid"]);
        if (status !== 200 || sid === "") throw this.failed(`POST /token answered ${status}`);
        return { sid, user: parseUser(body["user"]), checkAfterSeconds: parseCheckAfter(body["checkAfter"]) };
    }

    async check(sid: string): Promise<SessionCheck> {
        const { status, body } = await this.post("/api/v1/session/check", { sid });
        if (status === 200 && body["active"] === true) {
            return { active: true, user: parseUser(body["user"]), checkAfterSeconds: parseCheckAfter(body["checkAfter"]) };
        }
        if (status === 200 && body["active"] === false) return { active: false, reason: text(body["reason"]) || "unknown" };
        throw this.failed(`POST /session/check answered ${status}`);
    }

    async accountStatus(ids: string[]): Promise<Map<string, AccountStatus>> {
        const result = new Map<string, AccountStatus>();
        for (let i = 0; i < ids.length; i += MAX_IDS) {
            const { status, body } = await this.post("/api/v1/users/check", { ids: ids.slice(i, i + MAX_IDS) });
            if (status !== 200) throw this.failed(`POST /users/check answered ${status}`);
            for (const [id, value] of Object.entries((body["users"] ?? {}) as Record<string, AccountStatus>)) result.set(id, value);
        }
        return result;
    }

    private page(path: string, query: Record<string, string>): string {
        return `${this.config.publicUrl}${path}?${new URLSearchParams(query).toString()}`;
    }

    private failed(why: string, pauseMs = PAUSE_DOWN_MS): SignInUnavailableError {
        this.pausedUntil = this.now().getTime() + pauseMs;
        this.log(`sign-in service: ${why}; next try in ${pauseMs / 1000} s`);
        return new SignInUnavailableError(why);
    }

    private async post(path: string, payload: unknown): Promise<{ status: number; body: Record<string, unknown> }> {
        if (!this.available) throw new SignInUnavailableError("waiting before the next try");
        let response: Response;
        let body: Record<string, unknown> = {};
        try {
            response = await fetch(this.config.apiUrl + path, {
                method: "POST",
                redirect: "error",
                signal: AbortSignal.timeout(TIMEOUT_MS),
                headers: {
                    authorization: `Basic ${Buffer.from(`${this.config.clientId}:${this.config.clientSecret}`).toString("base64")}`,
                    "content-type": "application/json",
                },
                body: JSON.stringify(payload),
            });
            const parsed: unknown = await response.json().catch(() => null);
            if (parsed !== null && typeof parsed === "object") body = parsed as Record<string, unknown>;
        } catch (error) {
            throw this.failed(`POST ${path} failed (${(error as Error).name})`);
        }
        if (response.status === 401) throw this.failed("it refuses this application's client id or secret (AUTH_CLIENT_SECRET)", PAUSE_REFUSED_MS);
        return { status: response.status, body };
    }
}
