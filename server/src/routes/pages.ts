// Server-rendered pages (EJS): landing, features, download, documentation, browser check, sign-in,
// registration, projects, account.

import type { FastifyInstance, FastifyReply, FastifyRequest } from "fastify";

import { type AppContext, SESSION_COOKIE } from "../http/context.js";
import { safeNext } from "../http/security.js";
import { HttpError } from "../services/errors.js";
import type { SiteContent } from "../services/siteContent.js";

type Form = Record<string, string | undefined>;

export async function pageRoutes(app: FastifyInstance, ctx: AppContext, site: SiteContent): Promise<void> {
    const AUTH_RATE = { config: { rateLimit: { max: ctx.config.authRatePerMinute, timeWindow: "1 minute" } } };
    const base = ctx.config.base;
    const url = (path: string): string => `${base}${path}`;
    const cookiePath = base === "" ? "/" : `${base}/`;
    const setSessionCookie = (reply: FastifyReply, token: string): void => {
        reply.setCookie(SESSION_COOKIE, token, {
            path: cookiePath,
            httpOnly: true,
            secure: ctx.config.cookieSecure,
            sameSite: "strict",
            maxAge: ctx.sessions.lifetimeSeconds(),
        });
    };
    const requireUser = (request: FastifyRequest, reply: FastifyReply): boolean => {
        if (request.auth) return true;
        void reply.redirect(url(`/login?next=${encodeURIComponent(base + request.url)}`));
        return false;
    };
    const page = (request: FastifyRequest, extra: Record<string, unknown>) => ({
        user: request.auth?.user ?? null,
        csrf: request.auth?.csrfToken ?? "",
        registrationOpen: ctx.config.registration === "open",
        section: request.url.split(/[/?]/)[1] ?? "", // the top menu entry of the page: /docs/sdk -> docs
        ...extra,
    });

    app.get("/", async (request, reply) => {
        if (request.auth) return reply.redirect(url("/projects"));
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

    // --- Sign-in and registration ---------------------------------------------------------------------

    app.get("/login", async (request, reply) => {
        const next = safeNext((request.query as Form)["next"], base);
        if (request.auth) return reply.redirect(next);
        return reply.view("login.ejs", page(request, { title: "Sign in", next, error: null, email: "" }));
    });

    app.post("/login", AUTH_RATE, async (request, reply) => {
        const form = request.body as Form;
        const next = safeNext(form["next"], base);
        const provider = ctx.auth.get("password");
        if (!provider) throw new HttpError(404, "Password sign-in is not enabled.");
        const outcome = await provider.signIn({ fields: { email: form["email"] ?? "", password: form["password"] ?? "" } });
        if (!outcome.ok) {
            return reply.status(outcome.status).view("login.ejs", page(request, { title: "Sign in", next, error: outcome.error, email: form["email"] ?? "" }));
        }
        const { token } = await ctx.sessions.create(outcome.identity.userId);
        setSessionCookie(reply, token);
        return reply.redirect(next, 303);
    });

    app.get("/register", async (request, reply) => {
        if (request.auth) return reply.redirect(url("/projects"));
        return reply.view("register.ejs", page(request, { title: "Create account", error: null, field: null, email: "" }));
    });

    app.post("/register", AUTH_RATE, async (request, reply) => {
        const form = request.body as Form;
        const provider = ctx.auth.get("password");
        if (!provider) throw new HttpError(404, "Password sign-in is not enabled.");
        if ((form["password"] ?? "") !== (form["password2"] ?? "")) {
            return reply.status(400).view("register.ejs", page(request, { title: "Create account", error: "The two passwords differ.", field: "password2", email: form["email"] ?? "" }));
        }
        const outcome = await provider.register({ fields: { email: form["email"] ?? "", password: form["password"] ?? "" } });
        if (!outcome.ok) {
            return reply.status(outcome.status).view("register.ejs", page(request, { title: "Create account", error: outcome.error, field: outcome.field ?? null, email: form["email"] ?? "" }));
        }
        const { token } = await ctx.sessions.create(outcome.identity.userId);
        setSessionCookie(reply, token);
        return reply.redirect(url("/projects"), 303);
    });

    app.post("/logout", async (request, reply) => {
        if (request.auth) await ctx.sessions.revoke(request.auth.session.id);
        reply.clearCookie(SESSION_COOKIE, { path: cookiePath });
        return reply.redirect(url("/"), 303);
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

    const accountView = async (request: FastifyRequest, extra: Record<string, unknown>) => {
        const userId = request.auth!.user.id;
        return page(request, {
            title: "Account",
            usage: await ctx.store.blobs.usageForUser(userId),
            quota: request.auth!.user.storageQuotaBytes,
            providers: (await ctx.store.identities.listForUser(userId)).map((i) => i.provider),
            message: null,
            error: null,
            ...extra,
        });
    };

    app.get("/account", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        return reply.view("account.ejs", await accountView(request, {}));
    });

    app.post("/account/password", AUTH_RATE, async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        const form = request.body as Form;
        if ((form["next"] ?? "") !== (form["next2"] ?? "")) {
            return reply.status(400).view("account.ejs", await accountView(request, { error: "The two new passwords differ." }));
        }
        const problem = await ctx.password.changePassword(request.auth!.user.id, form["current"] ?? "", form["next"] ?? "");
        if (problem) return reply.status(400).view("account.ejs", await accountView(request, { error: problem }));
        await ctx.sessions.revokeOthers(request.auth!.user.id, request.auth!.session.id);
        return reply.view("account.ejs", await accountView(request, { message: "Password changed. Other sessions were signed out." }));
    });

    app.post("/account/sessions/revoke", async (request, reply) => {
        if (!requireUser(request, reply)) return reply;
        await ctx.sessions.revokeOthers(request.auth!.user.id, request.auth!.session.id);
        return reply.view("account.ejs", await accountView(request, { message: "Every other session was signed out." }));
    });
}
