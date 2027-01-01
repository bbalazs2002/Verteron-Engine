// Builds the browser code of the app service into public/ and copies the brand and font files from the
// repository (the single sources: docs/design/logos, editor/assets/fonts). Renders the user guide (docs/guide)
// and the SDK version into generated/site.json, which the pages read.

import { cp, mkdir, rm } from "node:fs/promises";
import path from "node:path";
import { fileURLToPath } from "node:url";

import { build } from "esbuild";

import { buildSiteContent } from "./site-content.mjs";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const repo = path.resolve(root, "..");
const out = path.join(root, "public");
const minify = process.env.VERTERON_DEV !== "1";

await rm(path.join(out, "js"), { recursive: true, force: true });
await build({
    entryPoints: { site: "client/site.ts", "editor-bridge": "client/editor/bridge.ts", "browser-check": "client/browserCheck/main.ts" },
    absWorkingDir: root,
    outdir: path.join(out, "js"),
    bundle: true,
    format: "iife",
    target: "es2022",
    minify,
    sourcemap: true,
    legalComments: "none",
});
// The code editor: an ES module chunk set loaded on first use, plus its worker.
await build({
    entryPoints: ["client/editor/monacoEntry.ts"],
    absWorkingDir: root,
    outdir: path.join(out, "js", "monaco"),
    bundle: true,
    splitting: true,
    format: "esm",
    target: "es2022",
    minify,
    loader: { ".ttf": "file" },
    legalComments: "linked",
});
await build({
    entryPoints: { "editor.worker": "client/editor/monacoWorker.ts" },
    absWorkingDir: root,
    outdir: path.join(out, "js", "monaco"),
    bundle: true,
    format: "iife",
    target: "es2022",
    minify,
    legalComments: "none",
});

await mkdir(path.join(out, "brand"), { recursive: true });
for (const name of ["verteron-icon.svg", "verteron-logo-dark.svg", "verteron-logo-dark-animated.svg", "verteron-mark.svg"]) {
    await cp(path.join(repo, "docs", "design", "logos", name), path.join(out, "brand", name));
}
await mkdir(path.join(out, "fonts"), { recursive: true });
for (const name of ["Inter-Regular.ttf", "Inter-SemiBold.ttf", "JetBrainsMono-Regular.ttf", "VerteronDisplay-Regular.ttf", "Inter-OFL.txt", "JetBrainsMono-OFL.txt"]) {
    await cp(path.join(repo, "editor", "assets", "fonts", name), path.join(out, "fonts", name));
}
await buildSiteContent(repo, path.join(root, "generated", "site.json"));
console.log("client built");
