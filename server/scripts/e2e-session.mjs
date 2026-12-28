#!/usr/bin/env node
// CI helper: registers a fresh account on a running app service, creates a project and prints the session
// cookie and the editor URL as shell assignments (COOKIE=..., EDITOR_URL=...), for tools/webcheck.mjs.
//
// Usage: node server/scripts/e2e-session.mjs http://127.0.0.1:8082

const base = process.argv[2] ?? "http://127.0.0.1:8082";
const origin = new URL(base).origin;
let cookie = "";

async function request(path, options = {}) {
    const response = await fetch(base + path, {
        redirect: "manual",
        ...options,
        headers: { origin, ...(cookie ? { cookie } : {}), ...(options.headers ?? {}) },
    });
    for (const line of response.headers.getSetCookie()) {
        const pair = line.split(";")[0];
        if (pair.startsWith("vt_session=")) cookie = pair;
    }
    return response;
}

const form = (fields) => ({
    method: "POST",
    headers: { "content-type": "application/x-www-form-urlencoded" },
    body: new URLSearchParams(fields).toString(),
});

const email = `ci-${Date.now()}@example.com`;
const password = "ci password for the editor check";
const registered = await request("/register", form({ email, password, password2: password }));
if (registered.status !== 303) throw new Error(`registration failed: HTTP ${registered.status}`);
const page = await (await request("/projects")).text();
const csrf = /name="_csrf" value="([^"]+)"/.exec(page)?.[1];
if (!csrf) throw new Error("no CSRF token on the projects page");
const created = await request("/projects", form({ _csrf: csrf, name: "CI project" }));
const location = created.headers.get("location");
if (created.status !== 303 || !location?.includes("/editor/")) throw new Error(`project creation failed: HTTP ${created.status}`);
console.log(`COOKIE=${cookie}`);
console.log(`EDITOR_URL=${origin}${location}`);
