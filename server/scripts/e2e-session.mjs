#!/usr/bin/env node
// CI helper: signs a new person in to a running app service, creates a project and prints the session cookie and the
// editor URL as shell assignments (COOKIE=..., EDITOR_URL=...), for tools/webcheck.mjs. The app service must use the
// stand-in for the sign-in service (dist/test/devAuth.js).
//
// Usage: node server/scripts/e2e-session.mjs http://127.0.0.1:8082

const base = process.argv[2] ?? "http://127.0.0.1:8082";
const origin = new URL(base).origin;
const cookies = new Map();

async function request(url, options = {}) {
    const own = new URL(url, base).origin === origin;
    const cookie = [...cookies].map(([name, value]) => `${name}=${value}`).join("; ");
    const response = await fetch(new URL(url, base), {
        redirect: "manual",
        ...options,
        headers: { ...(own ? { origin, cookie } : {}), ...(options.headers ?? {}) },
    });
    for (const line of own ? response.headers.getSetCookie() : []) {
        const [, name, value] = /^([^=]+)=([^;]*)/.exec(line);
        if (value === "") cookies.delete(name);
        else cookies.set(name, value);
    }
    return response;
}

const form = (fields) => ({
    method: "POST",
    headers: { "content-type": "application/x-www-form-urlencoded" },
    body: new URLSearchParams(fields).toString(),
});

async function redirected(step, response) {
    const location = response.headers.get("location");
    if (response.status !== 303 || !location) throw new Error(`${step} failed: HTTP ${response.status}`);
    return location;
}

const authorize = await redirected("/login", await request("/login"));
const callback = await redirected("the sign-in", await request(authorize, form({ email: `ci-${Date.now()}@example.com` })));
await redirected("the callback", await request(callback));
const page = await (await request("/projects")).text();
const csrf = /name="_csrf" value="([^"]+)"/.exec(page)?.[1];
if (!csrf) throw new Error("no CSRF token on the projects page");
const editor = await redirected("project creation", await request("/projects", form({ _csrf: csrf, name: "CI project" })));
if (!editor.includes("/editor/")) throw new Error(`project creation led to ${editor}`);
console.log(`COOKIE=vt_session=${cookies.get("vt_session")}`);
console.log(`EDITOR_URL=${origin}${editor}`);
