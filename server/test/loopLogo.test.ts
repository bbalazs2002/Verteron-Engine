// The sign-in pages' logo (auth-theme) is the animated logo without its intro: made by tools/logo/make_loop_svg.mjs.

import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

const repo = (path: string) => fileURLToPath(new URL(`../../../${path}`, import.meta.url));

test("the idle logo is in step with the animated one and has no intro", () => {
    const stored = readFileSync(repo("docs/design/logos/verteron-logo-dark-loop.svg"), "utf8");
    const made = execFileSync(process.execPath, [repo("tools/logo/make_loop_svg.mjs"), repo("docs/design/logos/verteron-logo-dark-animated.svg")], { encoding: "utf8" });
    assert.equal(stored, made, "run tools/logo/make_loop_svg.mjs again");
    const animations = stored.match(/animation:vx[^};]+/g) ?? [];
    assert.ok(animations.length > 0);
    for (const animation of animations) assert.match(animation, / infinite$/);
    for (const [, delay] of stored.matchAll(/animation-delay:([^"]+)"/g)) assert.match(delay!, /^-/, "runs from the first frame");
});
