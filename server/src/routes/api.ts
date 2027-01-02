// JSON API under /api (Architecture 13.5). Every route needs a session; project routes check ownership.

import type { Readable } from "node:stream";

import type { FastifyInstance, FastifyRequest } from "fastify";

import type { ProjectSave } from "../domain.js";
import type { AppContext } from "../http/context.js";
import { buildJson } from "../services/buildService.js";
import { HttpError, badRequest, signInUnavailable } from "../services/errors.js";
import { LIMITS } from "../services/limits.js";

type Params = Record<string, string>;

function userOf(request: FastifyRequest): string {
    if (request.authUnknown) throw signInUnavailable();
    if (!request.auth) throw new HttpError(401, "Sign in first.", "unauthenticated");
    return request.auth.user.id;
}

const saveJson = (save: ProjectSave) => ({
    id: save.id,
    kind: save.kind,
    label: save.label,
    engineVersion: save.engineVersion,
    sizeBytes: save.sizeBytes,
    createdAt: save.createdAt.toISOString(),
});

async function readLimited(stream: Readable, limit: number): Promise<Buffer> {
    const chunks: Buffer[] = [];
    let size = 0;
    for await (const chunk of stream) {
        size += (chunk as Buffer).length;
        if (size > limit) throw new HttpError(413, `The request body is larger than ${limit} bytes.`, "too_large");
        chunks.push(chunk as Buffer);
    }
    return Buffer.concat(chunks);
}

function rawBody(request: FastifyRequest): Readable {
    const body = request.body as Readable | undefined;
    if (!body || typeof (body as Readable).pipe !== "function") throw badRequest("Send the bytes as application/octet-stream.");
    return body;
}

export async function apiRoutes(app: FastifyInstance, ctx: AppContext): Promise<void> {
    app.addHook("onRequest", async (request) => {
        userOf(request);
    });
    await app.register(import("@fastify/rate-limit"), {
        max: 1200,
        timeWindow: "1 minute",
        keyGenerator: (request) => request.auth?.user.id ?? request.ip,
    });

    app.get("/me", async (request) => {
        const auth = request.auth!;
        return {
            id: auth.user.id,
            email: auth.user.email,
            name: auth.user.name,
            // For a page that outlived its session: it goes on with the one from a new sign-in in another tab.
            csrfToken: auth.csrfToken,
            storageQuotaBytes: auth.user.storageQuotaBytes,
            usageBytes: await ctx.store.blobs.usageForUser(auth.user.id),
        };
    });

    app.get("/limits", async () => ({ ...LIMITS, manualSaveLimit: ctx.config.manualSaveLimit }));
    app.get("/engine/versions", async () => ({ current: ctx.config.version, supported: ctx.engines.hosted() }));

    // --- Projects ----------------------------------------------------------------------------------------

    const projectJson = (p: { id: string; name: string; engineVersion: string; createdAt: Date; updatedAt: Date }) => ({
        id: p.id,
        name: p.name,
        engineVersion: p.engineVersion,
        createdAt: p.createdAt.toISOString(),
        updatedAt: p.updatedAt.toISOString(),
    });

    app.get("/projects", async (request) => (await ctx.projects.list(userOf(request))).map(projectJson));
    app.post("/projects", async (request, reply) => {
        const project = await ctx.projects.create(userOf(request), (request.body as { name?: unknown } | undefined)?.name);
        return reply.status(201).send(projectJson(project));
    });
    app.get("/projects/:id", async (request) => projectJson(await ctx.projects.owned(userOf(request), (request.params as Params)["id"]!)));
    app.patch("/projects/:id", async (request) =>
        projectJson(await ctx.projects.rename(userOf(request), (request.params as Params)["id"]!, (request.body as { name?: unknown } | undefined)?.name)),
    );
    // Moves the project to another hosted engine; 409 with a code says why not (engine_confirm: send again
    // with confirm: true after the user agreed to a breaking upgrade).
    app.put("/projects/:id/engine", async (request) => {
        const body = (request.body ?? {}) as { version?: unknown; confirm?: unknown };
        return projectJson(await ctx.engines.change(userOf(request), (request.params as Params)["id"]!, body.version, body.confirm === true));
    });
    app.delete("/projects/:id", async (request, reply) => {
        await ctx.projects.delete(userOf(request), (request.params as Params)["id"]!);
        return reply.status(204).send();
    });

    // --- Game code builds ---------------------------------------------------------------------------------

    app.post("/projects/:id/builds", { bodyLimit: 2 * 1024 * 1024 }, async (request, reply) => {
        const build = await ctx.builds.request(userOf(request), (request.params as Params)["id"]!, request.body);
        return reply.status(202).send(buildJson(build));
    });
    // ?state=<the state the client knows>: answers when it changes, or after ~25 s (long-poll).
    app.get("/builds/:buildId", async (request) => {
        const query = request.query as Record<string, string | undefined>;
        const build = await ctx.builds.wait(userOf(request), (request.params as Params)["buildId"]!, query["state"], 25_000);
        return buildJson(build);
    });
    app.get("/builds/:buildId/module", async (request, reply) => {
        const module = ctx.builds.module(userOf(request), (request.params as Params)["buildId"]!);
        return reply.header("content-type", "application/wasm").header("cache-control", "no-store").send(module);
    });

    // --- Saves -------------------------------------------------------------------------------------------

    app.get("/projects/:id/saves", async (request) => {
        const saves = await ctx.saves.list(userOf(request), (request.params as Params)["id"]!);
        return { saves: saves.map(saveJson), manualLimit: ctx.config.manualSaveLimit };
    });
    const saveBodyLimit = { bodyLimit: 8 * 1024 * 1024 };
    app.put("/projects/:id/saves/autosave", saveBodyLimit, async (request) =>
        saveJson(await ctx.saves.create(userOf(request), (request.params as Params)["id"]!, "autosave", (request.body ?? {}) as { manifest: unknown })),
    );
    app.post("/projects/:id/saves", saveBodyLimit, async (request, reply) => {
        const save = await ctx.saves.create(userOf(request), (request.params as Params)["id"]!, "manual", (request.body ?? {}) as { manifest: unknown });
        return reply.status(201).send(saveJson(save));
    });
    app.get("/projects/:id/saves/:saveId/manifest", async (request) => {
        const params = request.params as Params;
        const { save, manifest } = await ctx.saves.manifest(userOf(request), params["id"]!, params["saveId"]!);
        return { save: saveJson(save), manifest };
    });
    app.delete("/projects/:id/saves/:saveId", async (request, reply) => {
        const params = request.params as Params;
        await ctx.saves.delete(userOf(request), params["id"]!, params["saveId"]!);
        return reply.status(204).send();
    });

    // --- Blobs -------------------------------------------------------------------------------------------

    app.post("/projects/:id/blobs/missing", saveBodyLimit, async (request) => {
        await ctx.projects.owned(userOf(request), (request.params as Params)["id"]!);
        return { missing: await ctx.blobs.missing(userOf(request), (request.body as { hashes?: unknown } | undefined)?.hashes) };
    });
    app.put("/projects/:id/blobs/:hash", async (request, reply) => {
        const params = request.params as Params;
        await ctx.projects.owned(userOf(request), params["id"]!);
        const declared = Number(request.headers["content-length"] ?? "0");
        const size = await ctx.blobs.putDirect(userOf(request), params["hash"]!, rawBody(request), Number.isFinite(declared) ? declared : 0);
        return reply.status(201).send({ hash: params["hash"], size });
    });
    app.get("/projects/:id/blobs/:hash", async (request, reply) => {
        const params = request.params as Params;
        await ctx.projects.owned(userOf(request), params["id"]!);
        const { stream, size } = await ctx.blobs.download(params["id"]!, params["hash"]!);
        return reply
            .header("Cache-Control", "private, max-age=31536000, immutable")
            .header("Content-Length", size)
            .type("application/octet-stream")
            .send(stream);
    });

    // --- Chunked, resumable uploads ------------------------------------------------------------------------

    app.post("/projects/:id/uploads", async (request, reply) => {
        const params = request.params as Params;
        const userId = userOf(request);
        await ctx.projects.owned(userId, params["id"]!);
        const body = (request.body ?? {}) as { hash?: unknown; size?: unknown };
        const result = await ctx.blobs.beginUpload(userId, params["id"]!, body.hash, body.size);
        return reply.status("done" in result ? 200 : 201).send(result);
    });
    app.get("/uploads/:uploadId", async (request) => ctx.blobs.uploadStatus(userOf(request), (request.params as Params)["uploadId"]!));
    app.put("/uploads/:uploadId/chunks/:index", async (request) => {
        const params = request.params as Params;
        const data = await readLimited(rawBody(request), LIMITS.chunkBytes);
        return ctx.blobs.putChunk(userOf(request), params["uploadId"]!, Number(params["index"]), data);
    });
    app.post("/uploads/:uploadId/complete", async (request) => ({
        hash: await ctx.blobs.completeUpload(userOf(request), (request.params as Params)["uploadId"]!),
    }));
    app.delete("/uploads/:uploadId", async (request, reply) => {
        await ctx.blobs.abortUpload(userOf(request), (request.params as Params)["uploadId"]!);
        return reply.status(204).send();
    });
}
