// Replaceable sign-in (Architecture 13.2). A provider turns a request into a verified identity; the session
// that follows does not depend on how the user signed in. New providers (GitHub, Google via OIDC) are new
// implementations registered in AuthProviderRegistry.

export interface VerifiedIdentity {
    userId: string;
    provider: string;
}

export interface AuthInput {
    fields: Record<string, string>; // form or JSON fields of the request
}

export type AuthOutcome =
    | { ok: true; identity: VerifiedIdentity }
    | { ok: false; status: number; error: string; field?: string };

export interface AuthProvider {
    readonly id: string;
    // Signs in an existing account.
    signIn(input: AuthInput): Promise<AuthOutcome>;
    // Creates an account (providers that cannot register return 404 here).
    register(input: AuthInput): Promise<AuthOutcome>;
}

export class AuthProviderRegistry {
    private readonly providers = new Map<string, AuthProvider>();

    add(provider: AuthProvider): this {
        if (this.providers.has(provider.id)) throw new Error(`auth provider ${provider.id} is registered twice`);
        this.providers.set(provider.id, provider);
        return this;
    }

    get(id: string): AuthProvider | undefined {
        return this.providers.get(id);
    }

    ids(): string[] {
        return [...this.providers.keys()];
    }
}
