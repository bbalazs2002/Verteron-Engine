// Server-rendered pages (EJS): landing, features, download, documentation, browser check, projects, account; and the
// way to the sign-in service and back.

import type { FastifyInstance, FastifyReply, FastifyRequest } from "fastify";

import { FLOW_SECONDS } from "../auth/signInFlow.js";
import { SignInRejectedError, type SignInService, SignInUnavailableError } from "../auth/signInService.js";
import { type AppContext, SESSION_COOKIE } from "../http/context.js";
import { safeNext } from "../http/security.js";
import { HttpError, signInUnavailable } from "../services/errors.js";
import type { SiteContent } from "../services/siteContent.js";

type Form = Record<string, string | undefined>;

export async function pageRoutes(app: FastifyInstance, ctx: AppContext, site: SiteContent): Promise<void> {
    const AUTH_RATE = { config: { rateLimit: { max: ctx.config.authRatePerMinute, timeWindow: "1 minute" } } };
    const base = ctx.config.base;
    const url = (path: string): string => `${base}${path}`;
    const cookiePath = base === "" ? "/" : `${base}/`;
    // Lax, not Strict: the first page after the sign-in is reached by redirects that start at the sign-in service.
    // Requests that change something are covered by the Origin check and the CSRF token.
    const cookieOptions = { httpOnly: true, secure: ctx.config.cookieSecure, sameSite: "lax" } as const;
    const requireUser = (request: FastifyRequest, reply: FastifyReply): boolean => {
        if (request.authUnknown) throw signInUnavailable();
        if (request.auth) return true;
        void reply.redirect(url(`/login?next=${encodeURIComponent(base + request.url)}`));
        return false;
    };
    const page = (request: FastifyRequest, extra: Record<string, unknown>) => ({
        user: request.auth?.user ?? null,
        csrf: request.auth?.csrfToken ?? "",
        section: request.url.split(/[/?]/)[1] ?? "", // the top menu entry of the page: /docs/sdk -> docs
        ...extra,
    });

    app.get("/", async (request, reply) => {
        return reply.view("landing.ejs", page(request, { title: "Verteron Engine", sdk: site.sdk }));
    });

    // Whether the visitor's browser can run the editor (WebGPU, WebAssembly threads, ...): checked client-side.
    app.get("/browser-check", async (request, reply) => {
        return reply.view("browser-check.ejs", page(request, { title: "Browser check" }));
    });

    // --- Public pages: what the engine can do, downloads and the user guide (docs/guide) ----------------

    app.get("/features", async (request, reply) => {
        return reply.view("features.ejs", page(request, { title: "Features", sdk: site.sdk }));
    });

    app.get("/download", async (request, reply) => {
        return reply.view("download.ejs", page(request, { title: "Download", sdks: site.sdkDownloads, repository: site.repository }));
    });

    app.get("/docs", async (request, reply) => {
        return reply.view("docs-index.ejs", page(request, { title: "Documentation", guide: site.guide, repository: site.repository }));
    });

    app.get("/docs/:slug", async (request, reply) => {
        const index = site.guide.findIndex((g) => g.slug === (request.params as { slug: string }).slug);
        const current = site.guide[index];
        if (!current) throw new HttpError(404, "This page does not exist.");
        return reply.view("docs-page.ejs", page(request, { title: current.title, guide: site.guide, current, next: site.guide[index + 1] ?? null }));
    });

    // --- Sign-in ----------------------------------------------------------------------------------------
    // The Installer's auth module signs people in (Architecture 13.2); there is no form and no password here.

    const signInOr503 = (): SignInService => {
        if (!ctx.signIn) throw new HttpError(503, "Signing in is not set up on this server.", "auth_unconfigured");
        return ctx.signIn;
    };

    app.get("/login", async (request, reply) => {
        const signIn = signInOr503();
        const next = safeNext((request.query as Form)["next"], base);
        if (request.authUnknown) throw signInUnavailable();
        if (request.auth) return reply.redirect(next);
        const flow = ctx.signInFlow.start(next);
        // Lax: the callback is a navigation that starts at the sign-in service, often on another site.
        reply.setCookie(flow.cookie.name, flow.cookie.value, { ...cookieOptions, path: `${base}/auth/`, maxAge: FLOW_SECONDS });
        return reply.header("Cache-Control", "no-store").redirect(signIn.authorizeUrl(flow.state, flow.codeChallenge), 303);
    });

    app.get("/auth/callback", AUTH_RATE, async (request, reply) => {
        const signIn = signInOr503();
        const query = request.query as Form;
        const state = typeof query["state"] === "string" ? query["state"] : "";
        const name = ctx.signInFlow.cookieName(state);
        const pending = ctx.signInFlow.resume(state, request.cookies[name]);
        reply.header("Cache-Control", "no-store").clearCookie(name, { path: `${base}/auth/` });
        // Nothing is retried by itself: a mistake in the settings must not become a redirect loop.
        const problem = (status: number, heading: string, message: string) =>
            reply.status(status).view("sign-in-problem.ejs", page(request, {
                title: "Sign in", section: "login", heading, message, retry: url(`/login?next=${encodeURIComponent(pending?.next ?? url("/projects"))}`),
            }));
        if (!pending) return problem(400, "Sign-in expired", "This sign-in was started too long ago or in another browser. Start again.");
        if (query["error"] === "access_denied") {
            return problem(403, "Invitation needed", "You were not signed in. Verteron is open to invited people only: if you have an invitation, open its link first.");
        }
        if (typeof query["code"] !== "string" || query["code"] === "") return problem(400, "Sign-in failed", "The sign-in service sent no answer that can be used.");
        try {
            const signedIn = await signIn.exchange(query["code"], pending.codeVerifier);
            const user = await ctx.accounts.signIn(signedIn.user);
            await ctx.sessions.end(request.cookies[SESSION_COOKIE]);
            const { token } = await ctx.sessions.create(user.id, signedIn);
            reply.setCookie(SESSION_COOKIE, token, { ...cookieOptions, path: cookiePath, maxAge: ctx.sessions.lifetimeSeconds() });
            return reply.redirect(pending.next, 303);
        } catch (error) {
            if (error instanceof SignInRejectedError) return problem(400, "Sign-in failed", "The sign-in took too long or was already used. Start again.");
            if (error instanceof SignInUnavailableError) return problem(503, "Sign-in failed", "The sign-in service cannot be reached right now. Try again in a minute.");
            throw error;
        }
    });

    // Links from before the central sign-in.
    app.get("/register", async (_request, reply) => reply.redirect(url("/login")));

    // Signs out of this device's central sign-in too, and so of every application there: signing out of this one
    // alone would let the next "Sign in" back in without a question.
    app.post("/logout", async (request, reply) => {
        await ctx.sessions.end(request.cookies[SESSION_COOKIE]);
        reply.clearCookie(SESSION_COOKIE, { path: cookiePath });
        return reply.redirect(ctx.signIn?.logoutUrl(ctx.signInFlow.newState()) ?? url("/"), 303);
    });

    // --- Projects ---------------------------------------------------------------------------------------

    // The engine dialog reopens with the server's answer when a change needs confirmation or is refused.
    interface EngineDialog { projectId: string; version: string; message: string; confirm: boolean }
    const projectsView = async (request: FastifyRequest, extra: { error?: string; engineDialog?: EngineDialog } = {}) => {
        const userId = request.auth!.user.id;
        return page(request, {
            title: "Projects",
            projects: await ctx.projects.list(userId),
            usage: await ctx.store.blobs.usageForUser(userId),
            quota: request.auth!.user.storageQuotaBytes,
            engines: ctx.engines.hosted(),
            oldAccounts: (await ctx.accounts.oldAccounts(request.auth!.user)).any,
            error: extra.error ?? null,
            engineDialog: extra.engineDialog ?? null,
        });
    };

    app.get("/projects", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        return reply.view("projects.ejs", await projectsView(request));
    });

    app.post("/projects", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        try {
            const project = await ctx.projects.create(request.auth!.user.id, (request.body as Form)["name"]);
            return reply.redirect(url(`/editor/${project.id}`), 303);
        } catch (error) {
            if (!(error instanceof HttpError) || error.status >= 500) throw error;
            return reply.status(error.status).view("projects.ejs", await projectsView(request, { error: error.message }));
        }
    });

    app.post("/projects/:id/engine", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        const projectId = (request.params as { id: string }).id;
        const form = request.body as Form;
        try {
            await ctx.engines.change(request.auth!.user.id, projectId, form["version"], form["confirm"] === "yes");
            return reply.redirect(url("/projects"), 303);
        } catch (error) {
            if (!(error instanceof HttpError) || error.status >= 500 || error.code === "not_found") throw error;
            const engineDialog = { projectId, version: String(form["version"] ?? ""), message: error.message, confirm: error.code === "engine_confirm" };
            return reply.status(error.status).view("projects.ejs", await projectsView(request, { engineDialog }));
        }
    });

    app.post("/projects/:id/rename", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        await ctx.projects.rename(request.auth!.user.id, (request.params as { id: string }).id, (request.body as Form)["name"]);
        return reply.redirect(url("/projects"), 303);
    });

    app.post("/projects/:id/delete", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        await ctx.projects.delete(request.auth!.user.id, (request.params as { id: string }).id);
        return reply.redirect(url("/projects"), 303);
    });

    // --- Account ----------------------------------------------------------------------------------------
    // Name, address, password and devices are the sign-in service's; storage and old projects are this one's.

    const accountView = async (request: FastifyRequest, extra: Record<string, unknown>) => {
        const user = request.auth!.user;
        return page(request, {
            title: "Account",
            usage: await ctx.store.blobs.usageForUser(user.id),
            quota: user.storageQuotaBytes,
            profileUrl: ctx.signIn?.profileUrl() ?? null,
            old: await ctx.accounts.oldAccounts(user),
            message: null,
            error: null,
            ...extra,
        });
    };

    app.get("/account", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        return reply.view("account.ejs", await accountView(request, {}));
    });

    // Projects from before the central sign-in: with the confirmed address, or with the old address and password.
    app.post("/account/old-projects", AUTH_RATE, async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        const form = request.body as Form;
        const user = request.auth!.user;
        const own = form["own"] === "yes";
        const moved = own ? await ctx.accounts.takeOverOwn(user) : await ctx.accounts.takeOverWithPassword(user, form["email"] ?? "", form["password"] ?? "");
        if (moved) return reply.redirect(url("/projects"), 303);
        const error = own ? "There is no old account with your address." : "The old email or the old password is wrong.";
        return reply.status(own ? 404 : 401).view("account.ejs", await accountView(request, { error }));
    });
}
