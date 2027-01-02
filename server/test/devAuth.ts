// A stand-in for the Installer's `auth` module, for the tests, CI and local development: the same HTTP interface
// (modules/auth/docs/client-contract.md there), without passwords. It is not part of the image (only dist/src is).
//
// On its own (after `npm run build`; the server gets the printed AUTH_* variables):
//   node dist/test/devAuth.js [port] [application address]
// The local Docker environment (local/compose.yml) sets DEV_AUTH_HOST (the address to listen on, e.g. 0.0.0.0),
// DEV_AUTH_URL (where the browser and the app reach it) and DEV_AUTH_STABLE_IDS=1: an account's id then comes from
// its email, so the same person keeps their projects across restarts of the stand-in.

import { createHash, randomBytes, randomUUID } from "node:crypto";
import { createServer, type IncomingMessage, type ServerResponse } from "node:http";
import type { AddressInfo } from "node:net";

import type { AuthConfig } from "../src/config.js";

export interface DevUser {
    id: string;
    email: string;
    name: string;
    emailVerified: boolean;
    access: boolean;
}

interface Code { user: DevUser; challenge: string; redirectUri: string }
interface AppSession { user: DevUser; device: string; ended: string | null }

const COOKIE = "dev_auth";
const escape = (text: string): string => text.replace(/[&<>"]/g, (c) => `&#${c.charCodeAt(0)};`);

async function readBody(request: IncomingMessage): Promise<string> {
    const chunks: Buffer[] = [];
    for await (const chunk of request) chunks.push(chunk as Buffer);
    return Buffer.concat(chunks).toString("utf8");
}

export class DevAuth {
    readonly users = new Map<string, DevUser>();
    readonly gone = new Set<string>();      // ids of deleted accounts
    readonly calls: string[] = [];          // every API call, in order
    mode: "up" | "down" | "refuse" = "up";  // down: 503; refuse: 401, as for a wrong client secret
    checkAfter = 60;
    stableIds = false;                      // ids derived from the email (the local environment)
    config!: AuthConfig;
    private readonly codes = new Map<string, Code>();
    private readonly sessions = new Map<string, AppSession>();
    private readonly devices = new Map<string, DevUser>(); // the browser's sign-in
    private readonly server = createServer((request, response) => {
        this.handle(request, response).catch((error: unknown) => response.writeHead(500).end(String(error)));
    });

    static async start(appUrl: string, port = 0, host = "127.0.0.1", publicUrl?: string): Promise<DevAuth> {
        const auth = new DevAuth();
        await new Promise<void>((resolve) => auth.server.listen(port, host, resolve));
        const url = publicUrl?.replace(/\/+$/, "") ?? `http://127.0.0.1:${(auth.server.address() as AddressInfo).port}`;
        auth.config = {
            publicUrl: url,
            apiUrl: url,
            clientId: "verteron",
            clientSecret: "development-secret",
            redirectUri: `${appUrl}/auth/callback`,
            homeUrl: `${appUrl}/`,
        };
        return auth;
    }

    async close(): Promise<void> {
        this.server.closeAllConnections();
        await new Promise<void>((resolve) => this.server.close(() => resolve()));
    }

    addUser(values: Partial<DevUser> = {}): DevUser {
        const id = this.stableIds && values.email ? stableId(values.email) : randomUUID();
        const user = { id, email: `user${randomBytes(4).toString("hex")}@example.com`, name: "Test User", emailVerified: true, access: true, ...values };
        this.users.set(user.id, user);
        return user;
    }

    deleteUser(id: string): void {
        this.endSessions(id, "user_deleted");
        this.users.delete(id);
        this.gone.add(id);
    }

    endSessions(userId: string, reason: string): void {
        for (const session of this.sessions.values()) if (session.user.id === userId) session.ended ??= reason;
    }

    // What the person does on the service's pages: signs in, and lands on the returned address of the application.
    visit(authorizeUrl: string, user: DevUser, device: string = randomUUID()): string {
        const query = new URL(authorizeUrl).searchParams;
        const redirectUri = query.get("redirect_uri") ?? "";
        if (query.get("client_id") !== this.config.clientId || redirectUri !== this.config.redirectUri) throw new Error("unknown client or redirect address");
        if (query.get("code_challenge_method") !== "S256" || !/^[\w-]{43}$/.test(query.get("code_challenge") ?? "")) throw new Error("bad code_challenge");
        const target = new URL(redirectUri);
        if (user.access) {
            const code = randomBytes(32).toString("base64url");
            this.codes.set(code, { user, challenge: query.get("code_challenge")!, redirectUri });
            this.devices.set(device, user);
            target.searchParams.set("code", `${code}.${device}`);
        } else {
            target.searchParams.set("error", "access_denied");
        }
        target.searchParams.set("state", query.get("state") ?? "");
        return target.toString();
    }

    private async handle(request: IncomingMessage, response: ServerResponse): Promise<void> {
        const url = new URL(request.url ?? "/", this.config.publicUrl);
        const html = (body: string) => response.writeHead(200, { "content-type": "text/html; charset=utf-8" }).end(`<!doctype html><title>Development sign-in</title>${body}`);
        const device = new RegExp(`${COOKIE}=([\\w-]+)`).exec(request.headers.cookie ?? "")?.[1];
        if (url.pathname.startsWith("/api/v1/")) return this.api(url.pathname.slice("/api/v1".length), request, response);
        if (url.pathname === "/authorize") {
            const known = device ? this.devices.get(device) : undefined;
            if (request.method === "POST" || known) {
                const form = new URLSearchParams(request.method === "POST" ? await readBody(request) : "");
                const email = form.get("email") ?? known?.email ?? "";
                const user = [...this.users.values()].find((u) => u.email === email) ?? this.addUser({ email, name: email.split("@")[0]! });
                const id: string = known && known.id === user.id ? device! : randomUUID();
                response.writeHead(303, { location: this.visit(url.href, user, id), "set-cookie": `${COOKIE}=${id}; Path=/; HttpOnly; SameSite=Lax` }).end();
                return;
            }
            html(`<form method="post"><label>Email <input name="email" type="email" value="dev@example.com" required autofocus></label> <button>Sign in</button></form>`);
            return;
        }
        if (url.pathname === "/logout") {
            if (device) this.endDevice(device);
            const back = url.searchParams.get("redirect_uri");
            if (back !== this.config.homeUrl) return void html("<p>Signed out.</p>");
            const target = new URL(back);
            if (url.searchParams.get("state")) target.searchParams.set("state", url.searchParams.get("state")!);
            response.writeHead(303, { location: target.href, "set-cookie": `${COOKIE}=; Path=/; Max-Age=0` }).end();
            return;
        }
        if (url.pathname === "/profile") return void html(`<p>The profile page. <a href="${escape(this.config.homeUrl)}login">Back</a></p>`);
        response.writeHead(404).end();
    }

    private endDevice(device: string): void {
        this.devices.delete(device);
        for (const session of this.sessions.values()) if (session.device === device) session.ended ??= "device_logout";
    }

    private async api(path: string, request: IncomingMessage, response: ServerResponse): Promise<void> {
        const body = JSON.parse((await readBody(request)) || "{}") as Record<string, unknown>;
        const json = (status: number, value: unknown) => void response.writeHead(status, { "content-type": "application/json" }).end(JSON.stringify(value));
        this.calls.push(path);
        if (this.mode === "down") return json(503, { error: "down" });
        const expected = `Basic ${Buffer.from(`${this.config.clientId}:${this.config.clientSecret}`).toString("base64")}`;
        if (this.mode === "refuse" || request.headers.authorization !== expected) return json(401, { error: "invalid_client" });
        const publicUser = ({ id, email, name, emailVerified }: DevUser) => ({ id, email, name, emailVerified });
        if (path === "/token") {
            const [key = "", device = ""] = String(body["code"]).split(".");
            const code = this.codes.get(key);
            this.codes.delete(key);
            const challenge = createHash("sha256").update(String(body["code_verifier"])).digest("base64url");
            if (!code || code.challenge !== challenge || code.redirectUri !== body["redirect_uri"]) return json(400, { error: "invalid_grant" });
            const sid = randomBytes(32).toString("base64url");
            this.sessions.set(sid, { user: code.user, device, ended: null });
            return json(200, { sid, user: publicUser(code.user), checkAfter: this.checkAfter });
        }
        if (path === "/session/check") {
            const session = this.sessions.get(String(body["sid"]));
            const reason = !session ? "expired" : (session.ended ?? (session.user.access ? null : "access_revoked"));
            return json(200, reason ? { active: false, reason } : { active: true, user: publicUser(session!.user), checkAfter: this.checkAfter });
        }
        if (path === "/users/check") {
            const ids = body["ids"] as string[];
            if (ids.length > 100) return json(400, { error: "invalid_request" });
            // With stable ids an account the stand-in has not seen since its restart is still someone's: active.
            const status = (id: string) => (this.gone.has(id) ? "deleted" : !this.users.has(id) ? (this.stableIds ? "active" : "unknown") : this.users.get(id)!.access ? "active" : "unlinked");
            return json(200, { users: Object.fromEntries(ids.map((id) => [id, status(id)])) });
        }
        return json(404, { error: "not_found" });
    }
}

// A UUID-shaped id from the email (the same email, the same account).
function stableId(email: string): string {
    const hex = createHash("sha256").update(email.trim().toLowerCase()).digest("hex");
    return `${hex.slice(0, 8)}-${hex.slice(8, 12)}-4${hex.slice(13, 16)}-8${hex.slice(17, 20)}-${hex.slice(20, 32)}`;
}

if (process.argv[1] && import.meta.url === new URL(`file://${process.argv[1]}`).href) {
    const env = process.env;
    const auth = await DevAuth.start(process.argv[3] ?? "http://127.0.0.1:2580", Number(process.argv[2] ?? 2590), env["DEV_AUTH_HOST"] || "127.0.0.1", env["DEV_AUTH_URL"] || undefined);
    auth.stableIds = env["DEV_AUTH_STABLE_IDS"] === "1";
    const { publicUrl, apiUrl, clientId, clientSecret, redirectUri } = auth.config;
    console.log(`AUTH_PUBLIC_URL=${publicUrl}\nAUTH_API_URL=${apiUrl}\nAUTH_CLIENT_ID=${clientId}\nAUTH_CLIENT_SECRET=${clientSecret}\nAUTH_REDIRECT_URI=${redirectUri}`);
}
