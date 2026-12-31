// Import project (Projects page): the zip reader (stored and deflated entries, damage detected) and what a zip
// turns into (name, a common top folder removed, hidden files skipped, a game export refused).

import assert from "node:assert/strict";
import { deflateRawSync } from "node:zlib";
import { describe, it } from "node:test";

import { crc32 } from "../client/editor/crc32.js";
import { readZip, ZipError } from "../client/editor/unzip.js";
import { planImport } from "../client/projectImportPlan.js";

const text = (s: string) => new TextEncoder().encode(s);

// One entry, stored (as the editor's export writes them) or deflated (as most other zip tools do).
function oneEntryZip(path: string, data: Uint8Array, deflate: boolean): Uint8Array {
    const name = text(path);
    const method = deflate ? 8 : 0;
    const packed = deflate ? deflateRawSync(data) : Buffer.from(data);
    const local = Buffer.alloc(30);
    local.writeUInt32LE(0x04034b50, 0);
    local.writeUInt16LE(20, 4);
    local.writeUInt16LE(method, 8);
    local.writeUInt32LE(crc32(data), 14);
    local.writeUInt32LE(packed.length, 18);
    local.writeUInt32LE(data.length, 22);
    local.writeUInt16LE(name.length, 26);
    const central = Buffer.alloc(46);
    central.writeUInt32LE(0x02014b50, 0);
    central.writeUInt16LE(20, 4);
    central.writeUInt16LE(20, 6);
    central.writeUInt16LE(method, 10);
    central.writeUInt32LE(crc32(data), 16);
    central.writeUInt32LE(packed.length, 20);
    central.writeUInt32LE(data.length, 24);
    central.writeUInt16LE(name.length, 28);
    central.writeUInt32LE(0, 42);
    const centralOffset = 30 + name.length + packed.length;
    const end = Buffer.alloc(22);
    end.writeUInt32LE(0x06054b50, 0);
    end.writeUInt16LE(1, 8);
    end.writeUInt16LE(1, 10);
    end.writeUInt32LE(46 + name.length, 12);
    end.writeUInt32LE(centralOffset, 16);
    return new Uint8Array(Buffer.concat([local, name, packed, central, name, end]));
}

describe("project import", () => {
    it("reads stored entries (the editor's own export)", async () => {
        const entries = await readZip(oneEntryZip("src/game.cpp", text("// game"), false));
        assert.deepEqual(entries.map((e) => e.path), ["src/game.cpp"]);
        assert.equal(new TextDecoder().decode(entries[0]!.data), "// game");
    });

    it("reads deflated entries and finds damage", async () => {
        const data = text("void f() {}\n".repeat(200));
        const zip = oneEntryZip("Game/src/game.cpp", data, true);
        const entries = await readZip(zip);
        assert.deepEqual(entries[0]!.data, data);
        const broken = zip.slice();
        broken[52] = broken[52]! ^ 0xff; // inside the compressed data (after the 30 + 17 byte local header)
        await assert.rejects(readZip(broken), ZipError);
        await assert.rejects(readZip(text("not a zip at all")), /not a zip/);
    });

    it("names the project after the file and drops a common folder and hidden files", () => {
        const plan = planImport("Spire-project.zip", [
            { path: "Spire/scenes/main.vtscene", data: text("{}") },
            { path: "Spire/assets/.vtkeep", data: text("") },
            { path: "Spire/.git/HEAD", data: text("ref") },
            { path: "__MACOSX/Spire/._x", data: text("") },
        ]);
        assert.equal(plan.name, "Spire");
        assert.deepEqual(plan.files.map((f) => f.path), ["scenes/main.vtscene", "assets/.vtkeep"]);
        assert.equal(plan.skipped.length, 2);
    });

    it("keeps a zip whose files all sit in one project folder as it is", () => {
        const plan = planImport("Only scenes.zip", [{ path: "scenes/main.vtscene", data: text("{}") }]);
        assert.deepEqual(plan.files.map((f) => f.path), ["scenes/main.vtscene"]);
        assert.equal(plan.name, "Only scenes");
    });

    it("refuses a game export and a zip without project folders", () => {
        assert.throws(() => planImport("Spire-game.zip", [{ path: "Spire/game.pak", data: text("") }]), /exported game/);
        assert.throws(() => planImport("x.zip", [{ path: "readme.txt", data: text("hi") }]), /does not look like/);
    });
});
