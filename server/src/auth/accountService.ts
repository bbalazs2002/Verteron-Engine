// Who a central account is in this service. A person is identified by the account's id only, never by the email
// address: people can change that without a confirmation. Accounts from before the central sign-in (an email and a
// password, provider "password") stay until their owner takes over the projects.

import type { User } from "../domain.js";
import { ConflictError, type Store } from "../repositories/store.js";
import { burnPasswordCheck, verifyPassword } from "./passwordHash.js";
import type { CentralUser } from "./signInService.js";

export const CENTRAL = "installer";
export const OLD_PASSWORD = "password";
const MAX_PASSWORD_LENGTH = 256;

export interface OldAccountOffer {
    any: boolean; // an account from before the central sign-in still waits for its owner
    own: { userId: string; projects: number } | null; // one with this person's confirmed address
}

const normalizeEmail = (email: string): string => email.trim().toLowerCase();

export class AccountService {
    constructor(private readonly store: Store, private readonly storageQuotaBytes: number) {}

    // The user of a central account; made at the first sign-in.
    async signIn(central: CentralUser): Promise<User> {
        const known = await this.find(central);
        if (known) return known;
        const user = await this.store.users.create(central.email, this.storageQuotaBytes, central);
        try {
            await this.store.identities.create(user.id, CENTRAL, central.id, null);
            return user;
        } catch (error) {
            await this.store.users.delete(user.id);
            if (!(error instanceof ConflictError)) throw error;
            const other = await this.find(central); // another tab was faster
            if (!other) throw error;
            return other;
        }
    }

    // Keeps the shown name and address up to date.
    async refresh(user: User, central: CentralUser): Promise<User> {
        if (user.email === central.email && user.name === central.name && user.emailVerified === central.emailVerified) return user;
        await this.store.users.updateProfile(user.id, central);
        return { ...user, email: central.email, name: central.name, emailVerified: central.emailVerified };
    }

    async oldAccounts(user: User): Promise<OldAccountOffer> {
        if (!(await this.store.identities.anyOf(OLD_PASSWORD))) return { any: false, own: null };
        const own = user.emailVerified ? await this.store.identities.find(OLD_PASSWORD, normalizeEmail(user.email)) : null;
        return { any: true, own: own ? { userId: own.userId, projects: (await this.store.projects.listByOwner(own.userId)).length } : null };
    }

    // Moves the projects of the old account with the person's own address. The address counts as proof only when a
    // maintainer entered it.
    async takeOverOwn(user: User): Promise<boolean> {
        const { own } = await this.oldAccounts(user);
        if (!own) return false;
        await this.store.users.merge(own.userId, user.id);
        return true;
    }

    async takeOverWithPassword(user: User, email: string, password: string): Promise<boolean> {
        const identity = await this.store.identities.find(OLD_PASSWORD, normalizeEmail(email));
        if (!identity?.secretHash || password.length > MAX_PASSWORD_LENGTH) {
            await burnPasswordCheck(password.slice(0, MAX_PASSWORD_LENGTH));
            return false;
        }
        if (!(await verifyPassword(password, identity.secretHash))) return false;
        await this.store.users.merge(identity.userId, user.id);
        return true;
    }

    // The maintainer's way (src/admin.ts): the old address belongs to the central account with this id.
    async takeOverByMaintainer(email: string, centralId: string): Promise<void> {
        const old = await this.store.identities.find(OLD_PASSWORD, normalizeEmail(email));
        if (!old) throw new Error(`there is no old account with the address ${email}`);
        const central = await this.store.identities.find(CENTRAL, centralId);
        if (!central) throw new Error(`the central account ${centralId} has not signed in to Verteron yet`);
        await this.store.users.merge(old.userId, central.userId);
    }

    private async find(central: CentralUser): Promise<User | null> {
        const identity = await this.store.identities.find(CENTRAL, central.id);
        const user = identity ? await this.store.users.byId(identity.userId) : null;
        return user ? this.refresh(user, central) : null;
    }
}
