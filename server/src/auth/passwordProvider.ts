// Email + password sign-in (argon2id). The identity's subject is the normalized email.

import type { Store } from "../repositories/store.js";
import { ConflictError } from "../repositories/store.js";
import type { AuthInput, AuthOutcome, AuthProvider } from "./authProvider.js";
import { burnPasswordCheck, hashPassword, verifyPassword } from "./passwordHash.js";

export const MIN_PASSWORD_LENGTH = 10;
export const MAX_PASSWORD_LENGTH = 256;
const EMAIL = /^[^\s@]{1,64}@[^\s@]{1,190}\.[^\s@]{2,63}$/;

export function normalizeEmail(email: string): string {
    return email.trim().toLowerCase();
}

export interface PasswordProviderOptions {
    registrationOpen: () => boolean;
    storageQuotaBytes: number;
}

export class PasswordAuthProvider implements AuthProvider {
    readonly id = "password";

    constructor(private readonly store: Store, private readonly options: PasswordProviderOptions) {}

    async signIn(input: AuthInput): Promise<AuthOutcome> {
        const email = normalizeEmail(input.fields["email"] ?? "");
        const password = input.fields["password"] ?? "";
        const identity = email ? await this.store.identities.find(this.id, email) : null;
        if (!identity?.secretHash || password.length > MAX_PASSWORD_LENGTH) {
            await burnPasswordCheck(password.slice(0, MAX_PASSWORD_LENGTH));
            return { ok: false, status: 401, error: "The email or the password is wrong." };
        }
        if (!(await verifyPassword(password, identity.secretHash))) {
            return { ok: false, status: 401, error: "The email or the password is wrong." };
        }
        return { ok: true, identity: { userId: identity.userId, provider: this.id } };
    }

    async register(input: AuthInput): Promise<AuthOutcome> {
        if (!this.options.registrationOpen()) {
            return { ok: false, status: 403, error: "Registration is closed on this server." };
        }
        const email = normalizeEmail(input.fields["email"] ?? "");
        const password = input.fields["password"] ?? "";
        if (!EMAIL.test(email)) {
            return { ok: false, status: 400, error: "Enter a valid email address.", field: "email" };
        }
        const problem = passwordProblem(password);
        if (problem) {
            return { ok: false, status: 400, error: problem, field: "password" };
        }
        if (await this.store.users.byEmail(email)) {
            return { ok: false, status: 409, error: "An account with this email already exists.", field: "email" };
        }
        const secret = await hashPassword(password);
        try {
            const user = await this.store.users.create(email, this.options.storageQuotaBytes);
            try {
                await this.store.identities.create(user.id, this.id, email, secret);
            } catch (error) {
                await this.store.users.delete(user.id);
                throw error;
            }
            return { ok: true, identity: { userId: user.id, provider: this.id } };
        } catch (error) {
            if (error instanceof ConflictError) {
                return { ok: false, status: 409, error: "An account with this email already exists.", field: "email" };
            }
            throw error;
        }
    }

    async changePassword(userId: string, current: string, next: string): Promise<string | null> {
        const identity = (await this.store.identities.listForUser(userId)).find((i) => i.provider === this.id);
        if (!identity?.secretHash || !(await verifyPassword(current, identity.secretHash))) {
            return "The current password is wrong.";
        }
        const problem = passwordProblem(next);
        if (problem) return problem;
        await this.store.identities.updateSecret(identity.id, await hashPassword(next));
        return null;
    }
}

export function passwordProblem(password: string): string | null {
    if (password.length < MIN_PASSWORD_LENGTH) return `Use at least ${MIN_PASSWORD_LENGTH} characters.`;
    if (password.length > MAX_PASSWORD_LENGTH) return `Use at most ${MAX_PASSWORD_LENGTH} characters.`;
    return null;
}
