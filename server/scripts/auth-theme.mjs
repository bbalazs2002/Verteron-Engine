#!/usr/bin/env node
// The look of the sign-in pages as the release carries it: auth-theme/style.css with the logo and the fonts from
// their own places, as the .tar.gz that deploy.json names (modules.auth.branding.theme).
//
// Usage: node server/scripts/auth-theme.mjs <out>.tar.gz

import { execFileSync } from "node:child_process";
import { cpSync, mkdirSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const out = process.argv[2];
if (!out) throw new Error("usage: auth-theme.mjs <out>.tar.gz");
const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
const dir = mkdtempSync(path.join(tmpdir(), "auth-theme-"));
try {
    mkdirSync(path.join(dir, "fonts"));
    cpSync(path.join(repo, "server/auth-theme/style.css"), path.join(dir, "style.css"));
    cpSync(path.join(repo, "docs/design/logos/verteron-logo-dark-animated.svg"), path.join(dir, "logo.svg"));
    for (const font of ["Inter-Regular.ttf", "Inter-SemiBold.ttf", "VerteronDisplay-Regular.ttf"]) {
        cpSync(path.join(repo, "editor/assets/fonts", font), path.join(dir, "fonts", font));
    }
    execFileSync("tar", ["--sort=name", "--mtime=@0", "--owner=0", "--group=0", "--numeric-owner", "-czf", path.resolve(out), "-C", dir, "."]);
} finally {
    rmSync(dir, { recursive: true, force: true });
}
