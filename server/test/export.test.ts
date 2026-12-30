import assert from "node:assert/strict";
import { describe, it } from "node:test";

import {
    assembleGameExport,
    buildGamePackage,
    exportFolderName,
    gameManifest,
    isGameFile,
    isSafePackagePath,
    PLAYER_FILES,
    playerPage,
} from "../src/export/gamePackage.js";

const bytes = (text: string) => new TextEncoder().encode(text);
const text = (data: Uint8Array) => new TextDecoder().decode(data);

// The same package as GamePackage.MatchesTheExportFormat (tests/asset/GamePackageTests.cpp).
const GOLDEN_HEX =
    "565450414b303031" + "01000000" + "00000000" + // magic, count 1, reserved
    "05000000" + "612e747874" + "2900000000000000" + "0200000000000000" + // "a.txt" at 41, 2 bytes
    "6869"; // "hi"

const PLAYER_HTML = "<!doctype html><html><head><title>Verteron Engine</title></head><body></body></html>";
const player = PLAYER_FILES.map((path) => ({ path, data: bytes(path === "index.html" ? PLAYER_HTML : `player:${path}`) }));

function readPackage(pak: Uint8Array): Map<string, string> {
    const view = new DataView(pak.buffer, pak.byteOffset, pak.byteLength);
    assert.equal(text(pak.subarray(0, 8)), "VTPAK001");
    const files = new Map<string, string>();
    let cursor = 16;
    for (let i = 0; i < view.getUint32(8, true); ++i) {
        const length = view.getUint32(cursor, true);
        const path = text(pak.subarray(cursor + 4, cursor + 4 + length));
        cursor += 4 + length;
        const offset = Number(view.getBigUint64(cursor, true));
        const size = Number(view.getBigUint64(cursor + 8, true));
        cursor += 16;
        files.set(path, text(pak.subarray(offset, offset + size)));
    }
    return files;
}

describe("game package", () => {
    it("writes the format the player reads", () => {
        const pak = buildGamePackage([{ path: "a.txt", data: bytes("hi") }]);
        assert.equal(Buffer.from(pak).toString("hex"), GOLDEN_HEX);
    });

    it("refuses paths the player would refuse", () => {
        for (const path of ["", "/etc/passwd", "../x", "a/../b", "a//b", "a/./b", "a/", "C:/x", "a\\b", "a\u0001"]) {
            assert.equal(isSafePackagePath(path), false, path);
            assert.throws(() => buildGamePackage([{ path, data: bytes("x") }]));
        }
        assert.equal(isSafePackagePath("assets/rock/Rock.obj"), true);
        assert.throws(() => buildGamePackage([{ path: "a", data: bytes("1") }, { path: "a", data: bytes("2") }]));
    });

    it("packs the scenes, assets and module only", () => {
        assert.ok(isGameFile("scenes/main.vtscene") && isGameFile("assets/a/b.png") && isGameFile("build/game.wasm"));
        assert.ok(!isGameFile("src/game.cpp") && !isGameFile("build/cache/x.o") && !isGameFile("notes.txt"));
        assert.ok(isGameFile("settings/input.vtinput") && !isGameFile("settings/editor.json"));
    });

    it("writes the manifest, with the module only when there is one", () => {
        const withCode = JSON.parse(gameManifest({ name: "Orbit", engine: "0.0.3", module: true }));
        assert.deepEqual(withCode, { format: "verteron.game", version: 1, name: "Orbit", scene: "scenes/main.vtscene", module: "build/game.wasm", engine: "0.0.3" });
        assert.equal(JSON.parse(gameManifest({ name: "x", engine: "1" }))["module"], undefined);
    });

    it("names the package and the title in the player page", () => {
        const page = playerPage(PLAYER_HTML, "Tom & <Jerry>");
        assert.match(page, /<title>Tom &amp; &lt;Jerry&gt;<\/title>/);
        assert.match(page, /<meta name="verteron-package" content="game.pak">\n<\/head>/);
        assert.equal(exportFolderName("My Game!"), "My_Game");
        assert.equal(exportFolderName("../.."), "game");
    });

    it("assembles the exported folder", () => {
        const projectFiles = [
            { path: "scenes/main.vtscene", data: bytes("{\"format\":\"verteron.scene\"}") },
            { path: "assets/rock.obj", data: bytes("v 0 0 0") },
            { path: "build/game.wasm", data: bytes("\0asm") },
            { path: "src/game.cpp", data: bytes("int x;") },
            { path: "build/cache/a.o", data: bytes("obj") },
        ];
        const result = assembleGameExport({ name: "Orbit Demo", engine: "0.0.3", projectFiles, player });
        assert.equal(result.folder, "Orbit_Demo");
        assert.deepEqual(result.warnings, []);
        assert.deepEqual(result.files.map((f) => f.path),
            [...PLAYER_FILES, "game.pak", "HOSTING.md", "serve.py"]);
        assert.deepEqual(result.packaged, ["assets/rock.obj", "build/game.wasm", "scenes/main.vtscene"]);
        const pak = readPackage(result.files.find((f) => f.path === "game.pak")!.data);
        assert.deepEqual([...pak.keys()], ["project.json", "assets/rock.obj", "build/game.wasm", "scenes/main.vtscene"]);
        assert.equal(JSON.parse(pak.get("project.json")!).module, "build/game.wasm");
        assert.match(text(result.files[0]!.data), /<title>Orbit Demo<\/title>/);
        assert.match(text(result.files.find((f) => f.path === "HOSTING.md")!.data), /Cross-Origin-Embedder-Policy: require-corp/);
    });

    it("warns about game code without a module and refuses a project without a scene", () => {
        const result = assembleGameExport({
            name: "x", engine: "0.0.3", player,
            projectFiles: [{ path: "scenes/main.vtscene", data: bytes("{}") }, { path: "src/game.cpp", data: bytes("") }],
        });
        assert.equal(result.warnings.length, 1);
        assert.equal(JSON.parse(readPackage(result.files.find((f) => f.path === "game.pak")!.data).get("project.json")!).module, undefined);
        assert.throws(() => assembleGameExport({ name: "x", engine: "1", player, projectFiles: [] }), /no scene/);
        assert.throws(() => assembleGameExport({ name: "x", engine: "1", player: [], projectFiles: [{ path: "scenes/main.vtscene", data: bytes("{}") }] }), /player file/);
    });
});
