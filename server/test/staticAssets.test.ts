// Every file the site's stylesheet loads (fonts, images) is in public/ after `npm run build` (a font that
// only existed in a developer's ignored folder once left the deployed pages without Verteron Display).

import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { describe, it } from "node:test";
import path from "node:path";
import { fileURLToPath } from "node:url";

const publicDir = fileURLToPath(new URL("../../public/", import.meta.url)); // from dist/test/

describe("static assets", () => {
    it("serves every url() of site.css", () => {
        const css = readFileSync(`${publicDir}css/site.css`, "utf8");
        const urls = [...css.matchAll(/url\(\s*["']?([^"')]+)["']?\s*\)/g)].map((m) => m[1]!).filter((u) => !u.startsWith("data:"));
        assert.ok(urls.some((u) => u.includes("VerteronDisplay")), "the stylesheet loads Verteron Display");
        for (const url of urls) {
            assert.ok(!url.startsWith("/"), `${url} ignores BASE_PATH: make it relative to the stylesheet`);
            assert.ok(existsSync(path.join(publicDir, "css", url)), `css/${url} is missing (copy it in scripts/build-client.mjs)`);
        }
    });
});
