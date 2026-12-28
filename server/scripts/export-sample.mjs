// Exports a small sample game the way the editor's "Export game" does (server/src/export/gamePackage.ts):
// a scene with a camera, a light, a ground plate and a cube that the starter game code bobs, packed with
// the player. CI serves the result and waits for the player's "game running" and the game's own log line.
//   node scripts/export-sample.mjs --player ../build/web-release/runtime --module <game.wasm> --out <dir>
// Needs the compiled server code (npx tsc -p tsconfig.json).

import { mkdir, readFile, writeFile } from "node:fs/promises";
import path from "node:path";
import { parseArgs } from "node:util";

import { assembleGameExport, PLAYER_FILES } from "../dist/src/export/gamePackage.js";

const { values } = parseArgs({ options: { player: { type: "string" }, module: { type: "string" }, out: { type: "string" } } });
if (!values.player || !values.out) {
    console.error("usage: export-sample.mjs --player <dir> [--module <game.wasm>] --out <dir>");
    process.exit(2);
}

const transform = (position, rotation = [0, 0, 0, 1], scale = [1, 1, 1]) => ({
    type: "vt::LocalTransform", version: 1, fields: { position, rotation, scale },
});
const name = (value) => ({ type: "vt::Name", version: 1, fields: { value } });
const scene = {
    format: "verteron.scene",
    version: 1,
    entities: [
        { id: 0, components: [name("Camera"), transform([0, 3, 9], [-0.1305262, 0, 0, 0.9914449]),
            { type: "vt::Camera", version: 1, fields: { fovDegrees: 55, nearPlane: 0.1, farPlane: 200, active: true } }] },
        { id: 1, components: [name("Sun"), transform([0, 6, 0], [-0.6532815, 0.2705981, 0.2705981, 0.6532815]),
            { type: "vt::Light", version: 2, fields: { type: 0, color: [1, 0.95, 0.9], intensity: 2.5, castShadows: true } }] },
        { id: 2, components: [name("Ground"), transform([0, -0.25, 0], [0, 0, 0, 1], [12, 0.5, 12]),
            { type: "vt::MeshRenderer", version: 2, fields: { mesh: "Cube", material: "Default", castShadows: true } }] },
        { id: 3, components: [name("Bobbing Cube"), transform([0, 1, 0]),
            { type: "vt::MeshRenderer", version: 2, fields: { mesh: "Cube", material: "Sky", castShadows: true } },
            { type: "vt::Spin", version: 1, fields: { axis: [0, 1, 0], radiansPerSecond: 0.8 } },
            { type: "Bob", version: 1, fields: { height: 0.6, speed: 2.5 } }] },
    ],
};

const encoder = new TextEncoder();
const projectFiles = [{ path: "scenes/main.vtscene", data: encoder.encode(JSON.stringify(scene, null, 2)) }];
if (values.module) {
    projectFiles.push({ path: "build/game.wasm", data: new Uint8Array(await readFile(values.module)) });
    projectFiles.push({ path: "src/game.cpp", data: encoder.encode("// sources are not exported\n") });
}
const player = await Promise.all(PLAYER_FILES.map(async (file) => ({ path: file, data: new Uint8Array(await readFile(path.join(values.player, file))) })));
const version = JSON.parse(await readFile(new URL("../package.json", import.meta.url), "utf8")).version;
const result = assembleGameExport({ name: "Sample Game", engine: version, projectFiles, player });
for (const file of result.files) {
    const target = path.join(values.out, file.path);
    await mkdir(path.dirname(target), { recursive: true });
    await writeFile(target, file.data);
}
for (const warning of result.warnings) console.warn(`warning: ${warning}`);
console.log(`exported ${result.packaged.length} project files and ${result.files.length} files to ${values.out}`);
