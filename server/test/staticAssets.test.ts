// Every file the site's stylesheet loads (fonts, images) is in public/ after `npm run build` (a font that
// only existed in a developer's ignored folder once left the deployed pages without Verteron Display).

import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";

const publicDir = fileURLToPath(new URL("../../public/", import.meta.url)); // from dist/test/

describe("static assets", () => {
    it("serves every url() of site.css", () => {
        const css = readFileSync(`${publicDir}css/site.css`, "utf8");
        const urls = [...css.matchAll(/url\("\/static\/([^"]+)"\)/g)].map((m) => m[1]!);
        assert.ok(urls.some((u) => u.includes("VerteronDisplay")), "the stylesheet loads Verteron Display");
        for (const url of urls) assert.ok(existsSync(publicDir + url), `public/${url} is missing (copy it in scripts/build-client.mjs)`);
    });
});
