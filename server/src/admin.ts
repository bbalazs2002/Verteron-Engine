// The maintainer's commands, run in the app's container:
//   docker exec verteron-app-1 node dist/src/admin.js accounts
//   ... accounts remove <central id> --confirm <central id>
//   ... claim <old email> <central id>

import { AccountService, CENTRAL, OLD_PASSWORD } from "./auth/accountService.js";
import { type AccountStatus, HttpSignInService, type SignInService } from "./auth/signInService.js";
import { loadConfig } from "./config.js";
import { createPool, createPostgresStore } from "./repositories/postgres.js";
import type { Store } from "./repositories/store.js";

export const USAGE = `Usage:
  accounts                                       people, the state of their central accounts, projects and storage
  accounts remove <central id> --confirm <same>  delete what a deleted central account left here (no way back)
  claim <old email> <central id>                 move the projects of an account from before the central sign-in`;

export interface AdminContext {
    store: Store;
    accounts: AccountService;
    signIn: SignInService | null;
}

const MB = 1024 * 1024;

async function statusOf(ctx: AdminContext, ids: string[]): Promise<Map<string, AccountStatus>> {
    if (!ctx.signIn) throw new Error("the AUTH_* variables are not set: the central accounts cannot be checked");
    return ctx.signIn.accountStatus(ids);
}

async function list(ctx: AdminContext): Promise<string[]> {
    const central = await ctx.store.identities.listByProvider(CENTRAL);
    const status = await statusOf(ctx, central.map((i) => i.subject));
    const lines: string[] = [];
    for (const identity of [...central, ...(await ctx.store.identities.listByProvider(OLD_PASSWORD))]) {
        const user = await ctx.store.users.byId(identity.userId);
        if (!user) continue;
        const state = identity.provider === CENTRAL ? `${status.get(identity.subject) ?? "unknown"}  ${identity.subject}` : "old account";
        const projects = (await ctx.store.projects.listByOwner(user.id)).length;
        const used = (await ctx.store.blobs.usageForUser(user.id)) / MB;
        lines.push(`${state}  ${user.email}  ${projects} projects  ${used.toFixed(1)} MB`);
    }
    return lines.length > 0 ? lines : ["No accounts yet."];
}

async function remove(ctx: AdminContext, id: string, confirmed: string | undefined): Promise<string[]> {
    const identity = await ctx.store.identities.find(CENTRAL, id);
    if (!identity) throw new Error(`there is no account ${id} here`);
    // Asked again now: only an account that is really gone may lose its projects.
    const status = (await statusOf(ctx, [id])).get(id);
    if (status !== "deleted") throw new Error(`the central account is ${status ?? "unknown"}, not deleted: nothing was removed`);
    if (confirmed !== id) throw new Error(`this deletes every project of ${id}; repeat the id after --confirm`);
    await ctx.store.users.delete(identity.userId);
    return [`Removed ${id} with its projects. Their files go with the next cleanup.`];
}

export async function runAdmin(ctx: AdminContext, args: string[]): Promise<string[]> {
    const [command, a, b, c, d] = args;
    if (command === "accounts" && args.length === 1) return list(ctx);
    if (command === "accounts" && a === "remove" && b && args.length <= 5 && (c === undefined || c === "--confirm")) return remove(ctx, b, d);
    if (command === "claim" && a && b && args.length === 3) {
        await ctx.accounts.takeOverByMaintainer(a, b);
        return [`The projects of ${a} now belong to ${b}.`];
    }
    throw new Error(USAGE);
}

async function main(): Promise<void> {
    const config = loadConfig();
    if (!config.databaseUrl) throw new Error("DATABASE_URL is not set");
    const store = createPostgresStore(createPool(config.databaseUrl, () => {}));
    try {
        const signIn = config.auth ? new HttpSignInService(config.auth) : null;
        const lines = await runAdmin({ store, accounts: new AccountService(store, config.storageQuotaBytes), signIn }, process.argv.slice(2));
        console.log(lines.join("\n"));
    } finally {
        await store.close();
    }
}

if (process.argv[1] && import.meta.url === new URL(`file://${process.argv[1]}`).href) {
    main().catch((error: unknown) => {
        console.error((error as Error).message);
        process.exit(1);
    });
}
