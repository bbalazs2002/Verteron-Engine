// The editor page: the built web editor's index.html (web/editor-shell.html) with its asset paths moved
// under /editor-app/ and the project bridge injected before the engine script, so the shell stays the
// single source of the loading and error screens.

import { readFile } from "node:fs/promises";
import path from "node:path";

import type { FastifyInstance } from "fastify";

import type { AppContext } from "../http/context.js";
import { HttpError, signInUnavailable } from "../services/errors.js";
import { LIMITS } from "../services/limits.js";

export function injectEditorPage(shell: string, bootstrap: unknown, base = ""): string {
    const json = JSON.stringify(bootstrap).replace(/</g, "\\u003c").replace(/\u2028/g, "\\u2028").replace(/\u2029/g, "\\u2029");
    const bridge = `<script>window.verteronProject = ${json};</script>\n<script src="${base}/static/js/editor-bridge.js"></script>\n`;
    let html = shell.replace(/(src|href)=(["']?)brand\//g, `$1=$2${base}/editor-app/brand/`);
    const script = /<script[^>]*\ssrc=["']?index\.js["']?[^>]*><\/script>/;
    if (!script.test(html)) throw new Error("the editor page has no index.js script tag");
    html = html.replace(script, (tag) => bridge + tag.replace(/src=(["']?)index\.js/, `src=$1${base}/editor-app/index.js`));
    return html;
}

export async function editorRoutes(app: FastifyInstance, ctx: AppContext): Promise<void> {
    let shell: string | null = null;
    const loadShell = async (): Promise<string> => {
        if (shell === null) {
            try {
                shell = await readFile(path.join(ctx.config.editorDir, "index.html"), "utf8");
            } catch {
                throw new HttpError(503, "The editor is not installed on this server.");
            }
        }
        return shell;
    };

    app.get("/editor/:projectId", async (request, reply) => {
        const base = ctx.config.base;
        if (request.authUnknown) throw signInUnavailable();
        if (!request.auth) return reply.redirect(`${base}/login?next=${encodeURIComponent(base + request.url)}`);
        const project = await ctx.projects.owned(request.auth.user.id, (request.params as { projectId: string }).projectId);
        const bootstrap = {
            api: `${base}/api`,
            staticBase: `${base}/static`,
            csrf: request.auth.csrfToken,
            userId: request.auth.user.id,
            project: { id: project.id, name: project.name, engineVersion: project.engineVersion },
            limits: { directBlobBytes: LIMITS.directBlobBytes, maxBlobBytes: LIMITS.maxBlobBytes, chunkBytes: LIMITS.chunkBytes },
            manualSaveLimit: ctx.config.manualSaveLimit,
            projectsUrl: `${base}/projects`,
            browserCheckUrl: `${base}/browser-check`,
            playerBase: `${base}/player-app`,
            version: ctx.config.version,
        };
        const html = injectEditorPage(await loadShell(), bootstrap, base);
        return reply.header("Cache-Control", "no-store").type("text/html; charset=utf-8").send(html);
    });
}
