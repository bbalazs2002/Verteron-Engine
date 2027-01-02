// Response headers and request checks shared by every route.

import type { FastifyReply, FastifyRequest } from "fastify";

// Cross-origin isolation (COOP/COEP) is required by the editor's threads (SharedArrayBuffer); everything is
// served from this origin, so it is set on every response. Pages other than the editor also get a strict CSP.
// `formTarget`: the sign-in service's origin; the sign-out form is redirected there, which form-action covers too.
export function setSecurityHeaders(reply: FastifyReply, strictCsp: boolean, formTarget = ""): void {
    reply.header("Cross-Origin-Opener-Policy", "same-origin");
    reply.header("Cross-Origin-Embedder-Policy", "require-corp");
    reply.header("Cross-Origin-Resource-Policy", "same-origin");
    reply.header("X-Content-Type-Options", "nosniff");
    reply.header("Referrer-Policy", "same-origin");
    reply.header("X-Frame-Options", "DENY");
    if (strictCsp) {
        reply.header(
            "Content-Security-Policy",
            `default-src 'self'; img-src 'self' data:; style-src 'self'; script-src 'self'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'; form-action ${`'self' ${formTarget}`.trim()}`,
        );
    }
}

// The project's own SVG files style and animate themselves with an inline <style>, which the pages' policy would
// stop in browsers that apply a response's policy to images. Scripts stay forbidden.
export function setImagePolicy(reply: FastifyReply): void {
    reply.header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'; sandbox");
}

// A cross-site request carries a foreign Origin; browsers send Origin on every POST/PUT/DELETE.
export function isCrossOrigin(request: FastifyRequest): boolean {
    const origin = request.headers.origin;
    if (!origin) return false;
    try {
        return new URL(origin).host !== request.headers.host;
    } catch {
        return true;
    }
}

export function isSafeMethod(method: string): boolean {
    return method === "GET" || method === "HEAD" || method === "OPTIONS";
}

// Only paths of this application are accepted after sign-in (no open redirects).
export function safeNext(raw: unknown, base: string, fallback = `${base}/projects`): string {
    const ok = typeof raw === "string" && raw.startsWith(`${base}/`) && !raw.startsWith("//") && !raw.includes("\\") && !raw.includes("/../");
    return ok ? (raw as string) : fallback;
}
