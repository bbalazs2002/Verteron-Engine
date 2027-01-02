// The compiler service over HTTP (internal network; Bearer token shared through the COMPILER_SECRET env).

import { CompilerBusyError, type BuildSource, type CompileOutcome, type GameCompilerClient } from "./buildService.js";

export class HttpCompilerClient implements GameCompilerClient {
    constructor(
        private readonly baseUrl: string,
        private readonly secret: string,
        private readonly timeoutMs = 10 * 60_000,
    ) {}

    async compile(files: BuildSource[], options: { noCache?: boolean } = {}): Promise<CompileOutcome> {
        const response = await fetch(new URL("/compile", this.baseUrl), {
            method: "POST",
            headers: { "content-type": "application/json", authorization: `Bearer ${this.secret}` },
            body: JSON.stringify(options.noCache === true ? { files, noCache: true } : { files }),
            signal: AbortSignal.timeout(this.timeoutMs),
        });
        if (response.status === 503) throw new CompilerBusyError();
        if (!response.ok) throw new Error(`compiler service answered ${response.status}`);
        const body = (await response.json()) as {
            ok?: unknown; message?: unknown; log?: unknown; diagnostics?: unknown; module?: unknown;
        };
        const diagnostics = Array.isArray(body.diagnostics) ? body.diagnostics.slice(0, 200).map((d: Record<string, unknown>) => ({
            file: String(d["file"] ?? ""),
            line: Number(d["line"] ?? 0) || 0,
            column: Number(d["column"] ?? 0) || 0,
            severity: String(d["severity"] ?? "error"),
            message: String(d["message"] ?? ""),
        })) : [];
        return {
            ok: body.ok === true,
            message: typeof body.message === "string" ? body.message : "",
            log: typeof body.log === "string" ? body.log : "",
            diagnostics,
            module: body.ok === true && typeof body.module === "string" ? Buffer.from(body.module, "base64") : null,
        };
    }
}
