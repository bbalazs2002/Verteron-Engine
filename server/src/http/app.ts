// The Fastify application: plugins, session resolution, CSRF/origin checks, error mapping and routes.

import { existsSync } from "node:fs";
import path from "node:path";

import cookie from "@fastify/cookie";
import formbody from "@fastify/formbody";
import rateLimit from "@fastify/rate-limit";
import fastifyStatic from "@fastify/static";
import view from "@fastify/view";
import ejs from "ejs";
import Fastify, { type FastifyError, type FastifyInstance, type FastifyRequest } from "fastify";

import { SignInUnavailableError } from "../auth/signInService.js";
import { HttpError } from "../services/errors.js";
import { apiRoutes } from "../routes/api.js";
import { editorRoutes } from "../routes/editor.js";
import { pageRoutes } from "../routes/pages.js";
import { isExperimental, loadSiteContent } from "../services/siteContent.js";
import { type AppContext, SESSION_COOKIE } from "./context.js";
import { isCrossOrigin, isSafeMethod, setImagePolicy, setSecurityHeaders } from "./security.js";

// Files that are the same for everybody: no session is looked up for them.
const PUBLIC_FILES = /^\/(?:static|editor-app|player-app)\/|^\/healthz(?:\?|$)/;

export interface BuildOptions {
    logger?: boolean;
}

export async function buildApp(ctx: AppContext, options: BuildOptions = {}): Promise<FastifyInstance> {
    const app = Fastify({
        logger: options.logger ?? false,
        trustProxy: ctx.config.trustProxy,
        bodyLimit: 1024 * 1024,
        disableRequestLogging: true,
    });

    const site = await loadSiteContent(ctx.config.rootDir);
    await app.register(cookie);
    await app.register(formbody, { bodyLimit: 64 * 1024 });
    await app.register(rateLimit, { global: false });
    await app.register(view, {
        engine: { ejs },
        root: path.join(ctx.config.rootDir, "views"),
        defaultContext: {
            version: ctx.config.version,
            base: ctx.config.base,
            experimental: isExperimental(`v${ctx.config.version}`, site.stableTags),
        },
    });
    await app.register(fastifyStatic, {
        root: path.join(ctx.config.rootDir, "public"),
        prefix: "/static/",
        maxAge: "1h",
    });
    if (existsSync(ctx.config.editorDir)) {
        await app.register(fastifyStatic, {
            root: ctx.config.editorDir,
            prefix: "/editor-app/",
            decorateReply: false,
            index: false,
            cacheControl: true,
            maxAge: 0, // revalidated with ETag: the files keep their names across releases
        });
    }

    if (existsSync(ctx.config.playerDir)) {
        // The player files a game export packs (fetched by the editor page; Architecture 18).
        await app.register(fastifyStatic, {
            root: ctx.config.playerDir,
            prefix: "/player-app/",
            decorateReply: false,
            index: false,
            cacheControl: true,
            maxAge: 0,
        });
    }

    // Raw bodies (blob uploads) stay streams; routes read them with their own limits.
    app.addContentTypeParser("application/octet-stream", (_request, payload, done) => done(null, payload));

    app.decorateRequest("auth", null);
    app.decorateRequest("authUnknown", false);
    const formTarget = ctx.config.auth ? new URL(ctx.config.auth.publicUrl).origin : "";
    app.addHook("onRequest", async (request, reply) => {
        const isEditor = request.url.startsWith("/editor/");
        setSecurityHeaders(reply, !isEditor && !request.url.startsWith("/editor-app/"), formTarget);
        if (request.url.startsWith("/static/brand/")) setImagePolicy(reply);
        if (!PUBLIC_FILES.test(request.url)) {
            try {
                request.auth = await ctx.sessions.resolve(request.cookies[SESSION_COOKIE]);
            } catch (error) {
                if (!(error instanceof SignInUnavailableError)) throw error;
                request.authUnknown = true; // the public pages still work; the others answer 503
            }
        }
        if (!isSafeMethod(request.method) && isCrossOrigin(request)) {
            throw new HttpError(403, "Cross-site request refused.", "cross_origin");
        }
    });
    // CSRF: every state-changing request of a signed-in user carries the session's token (header for the
    // API, hidden field for forms). Without a session only the sign-out form does anything (SameSite + Origin cover it).
    app.addHook("preHandler", async (request) => {
        if (isSafeMethod(request.method) || !request.auth) return;
        const header = request.headers["x-csrf-token"];
        const field = (request.body as { _csrf?: unknown } | undefined)?._csrf;
        const presented = typeof header === "string" ? header : typeof field === "string" ? field : undefined;
        if (!ctx.sessions.checkCsrf(request.auth.token, presented)) {
            throw new HttpError(403, "The form expired. Reload the page and try again.", "csrf");
        }
    });

    const errorPage = (request: FastifyRequest, status: number, message: string) => ({
        title: status === 404 ? "Not found" : "Error",
        status,
        message,
        user: request.auth?.user ?? null,
        csrf: request.auth?.csrfToken ?? "",
    });
    app.setErrorHandler((error: FastifyError | HttpError, request, reply) => {
        const status = error instanceof HttpError ? error.status : (error.statusCode ?? 500);
        if (status >= 500) request.log.error(error);
        const message = status >= 500 && !(error instanceof HttpError) ? "Internal server error." : error.message;
        if (request.url.startsWith("/api/") || request.url === "/healthz") {
            const body: Record<string, unknown> = { error: message, code: error instanceof HttpError ? error.code : "error" };
            if (error instanceof HttpError && error.details !== undefined) body["details"] = error.details;
            return reply.status(status).send(body);
        }
        return reply.status(status).view("error.ejs", errorPage(request, status, message));
    });
    app.setNotFoundHandler((request, reply) => {
        if (request.url.startsWith("/api/")) return reply.status(404).send({ error: "Not found.", code: "not_found" });
        return reply.status(404).view("error.ejs", errorPage(request, 404, "This page does not exist."));
    });

    app.get("/healthz", async (_request, reply) => {
        // `auth` only informs: a stopped sign-in service must not get this one restarted.
        const database = await ctx.ready();
        const auth = ctx.signIn?.available ?? false;
        return reply.status(database ? 200 : 503).send({ status: database ? "ok" : "degraded", version: ctx.config.version, database, auth });
    });

    await app.register(async (scope) => pageRoutes(scope, ctx, site));
    await app.register(async (scope) => editorRoutes(scope, ctx));
    await app.register(async (scope) => apiRoutes(scope, ctx), { prefix: "/api" });
    return app;
}
