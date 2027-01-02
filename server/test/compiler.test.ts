// The compiler service: the source policy (always), and a real compile with em++ when an emsdk is present
// (EMSDK points to it; CI's web job and the compiler image have one).

import assert from "node:assert/strict";
import { existsSync } from "node:fs";
import { mkdtemp, readFile, rm } from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { describe, test } from "node:test";
import { fileURLToPath } from "node:url";

import { GameCompiler } from "../src/compiler/compiler.js";
import { cleanLog, parseDiagnostics } from "../src/compiler/diagnostics.js";
import { exportFlag, loadModuleFlags } from "../src/compiler/moduleFlags.js";
import { validateFiles, type SourceFile } from "../src/compiler/sourcePolicy.js";
import { disallowedImports, loadAllowedImports, readWasmInfo } from "../src/compiler/wasmImports.js";

const repoRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
const sdkDir = path.join(repoRoot, "sdk");

function messages(files: SourceFile[]): string[] {
    return validateFiles(files).map((issue) => `${issue.file}:${issue.line}: ${issue.message}`);
}

const GAME = `#include <verteron/sdk.h>
#include <vector>
#include <algorithm>

struct Mover {
    float speed = 1.0f;
};
VT_COMPONENT(Mover, 1, VT_FIELD(speed, vt::Range(0.0f, 10.0f)));

static void Move(vt::SystemContext& ctx) {
    std::vector<float> speeds;
    ctx.Each<vt::LocalTransform, const Mover>([&](vt::LocalTransform& t, const Mover& m) {
        t.position.x += m.speed * ctx.DeltaTime();
        speeds.push_back(m.speed);
    });
    std::sort(speeds.begin(), speeds.end(), [](float a, float b) { return a < b; });
}

VT_GAME_MODULE(game) {
    game.Component<Mover>();
    game.System("Move", vt::Phase::Update, Move);
}
`;

describe("source policy", () => {
    test("accepts ordinary game code", () => {
        assert.deepEqual(messages([
            { path: "src/game.cpp", content: GAME + '#include "util/math.h"\n' },
            { path: "src/util/math.h", content: "#pragma once\n#define SQUARE(x) ((x) * (x))\n// asm in a comment\nconst char* s = \"asm EM_JS\";\n" },
        ]), []);
    });

    test("rejects bad file names, sizes and missing units", () => {
        assert.match(messages([{ path: "../etc/passwd.cpp", content: "" }]).join(), /not an allowed source file name/);
        assert.match(messages([{ path: "src/a.txt", content: "" }]).join(), /not an allowed source file name/);
        assert.match(messages([{ path: "/src/a.cpp", content: "" }]).join(), /not an allowed source file name/);
        assert.match(messages([{ path: "src/a.h", content: "" }]).join(), /no \.cpp file/);
        assert.match(messages([{ path: "src/a.cpp", content: "x".repeat(300 * 1024) }]).join(), /file too large/);
        assert.match(messages([{ path: "src/a.cpp", content: "" }, { path: "src/A.cpp", content: "" }]).join(), /duplicate/);
    });

    test("rejects includes that could read other files", () => {
        const bad = [
            '#include "/etc/passwd"',
            '#include "../secret.h"',
            "#include </etc/passwd>",
            "#include <../../etc/passwd>",
            "#define P </etc/passwd>\n#include P",
            "#include <emscripten.h>",
            "#include <emscripten/em_js.h>",
            "#include <sys/stat.h>",
            "#include <fstream>",
            '#include "missing.h"',
            "#embed \"/etc/passwd\"",
            "#include_next <vector>",
            "#line 1 \"x\"",
            "#pragma GCC dependency \"/etc/passwd\"",
            "#if __has_include(\"/etc/shadow\")\n#endif",
            "# /* split */ include \"/etc/passwd\"",
            "#inc\\\nlude \"/etc/passwd\"",
        ];
        for (const line of bad) {
            assert.notDeepEqual(messages([{ path: "src/a.cpp", content: line + "\n" }]), [], line);
        }
    });

    test("rejects assembly, JS bridges, custom imports, TLS and token pasting", () => {
        const bad = [
            'void f() { asm("unreachable"); }',
            'void f() { __asm__ volatile(""); }',
            "EM_JS(void, f, (), {})",
            "int f() { return EM_ASM_INT(0); }",
            '__attribute__((import_module("x"), import_name("y"))) void g();',
            '[[clang::import_name("y")]] void g();',
            "thread_local int counter;",
            '_Pragma("GCC dependency \\"/etc/passwd\\"")',
            "#define CAT(a, b) a##b\nCAT(as, m)(\"\");",
            "void f() { emscripten_run_script(\"\"); }",
            "void f() { __builtin_wasm_table_set(0, 0, nullptr); }",
            "a\\\nsm(\"\");",
        ];
        for (const line of bad) {
            assert.notDeepEqual(messages([{ path: "src/a.cpp", content: line + "\n" }]), [], line);
        }
    });

    test("comments and raw strings neither hide nor trigger anything", () => {
        assert.deepEqual(messages([{ path: "src/a.cpp", content: 'const char* t = R"x(asm("") #include "/etc/passwd")x";\n/* asm */ int n = 0;\n' }]), []);
        assert.notDeepEqual(messages([{ path: "src/a.cpp", content: '/* comment */ asm("");\n' }]), []);
    });
});

describe("diagnostics and imports", () => {
    test("parses clang output with project paths and cleans the log", () => {
        const output = "/tmp/w/job-1/src/game.cpp:12:5: error: expected ';' after expression\n" +
            "/opt/verteron/sdk/include/verteron/sdk.h:40:1: note: declared here\n" +
            "/emsdk/upstream/emscripten/cache/sysroot/include/c++/v1/vector:10:2: warning: something\n";
        const diagnostics = parseDiagnostics(output, "/tmp/w/job-1", "/opt/verteron/sdk");
        assert.deepEqual(diagnostics.map((d) => [d.file, d.line, d.severity]), [
            ["src/game.cpp", 12, "error"], ["<sdk>/include/verteron/sdk.h", 40, "note"], ["<system>/c++/v1/vector", 10, "warning"],
        ]);
        const log = cleanLog(output, "/tmp/w/job-1", "/opt/verteron/sdk");
        assert.doesNotMatch(log, /\/tmp\/w|\/emsdk|\/opt\/verteron/);
    });

    test("the allowlist file is the engine's", () => {
        const allowed = loadAllowedImports(path.join(sdkDir, "module-imports.txt"));
        assert.ok(allowed.has("malloc") && allowed.has("sinf") && allowed.has("_ZNSt3__122__libcpp_verbose_abortEPKcz"));
        assert.equal(allowed.has("printf"), false);
        const info = { hasDylink: true, imports: [
            { module: "env", name: "memory", kind: "memory" as const },
            { module: "env", name: "malloc", kind: "function" as const },
            { module: "env", name: "printf", kind: "function" as const },
            { module: "GOT.mem", name: "stderr", kind: "global" as const },
        ] };
        assert.deepEqual(disallowedImports(info, allowed).map((i) => i.name), ["printf", "stderr"]);
    });
});

const emsdk = process.env["EMSDK"];
const haveEmsdk = emsdk !== undefined && existsSync(path.join(emsdk, "upstream", "emscripten", "em++"));

describe("module flags", () => {
    test("the SDK's module-flags.json describes a shared-memory side module", () => {
        const flags = loadModuleFlags(sdkDir);
        for (const flag of ["-sSIDE_MODULE=2", "-fno-exceptions", "-fno-rtti", "-matomics", "-mbulk-memory"]) {
            assert.ok(flags.compile.includes(flag), flag);
        }
        assert.ok(flags.link.includes("-Wl,--shared-memory"));
        assert.equal(exportFlag(flags), "-sEXPORTED_FUNCTIONS=_vt_module_register,_vt_module_shutdown");
    });
});

describe("compiling with em++", { skip: haveEmsdk ? false : "EMSDK is not set" }, () => {
    test("builds a module, caches objects, reports errors and refused imports", async () => {
        const work = await mkdtemp(path.join(os.tmpdir(), "vt-compiler-"));
        try {
            const compiler = new GameCompiler({
                emsdkDir: emsdk!, sdkDir, workRoot: path.join(work, "jobs"), cacheDir: path.join(work, "cache"),
                compileTimeoutMs: 120_000, linkTimeoutMs: 120_000, maxModuleBytes: 8 * 1024 * 1024,
            });
            const { mkdir } = await import("node:fs/promises");
            await mkdir(path.join(work, "jobs"), { recursive: true });
            await compiler.init();

            const first = await compiler.compile([{ path: "src/game.cpp", content: GAME }]);
            assert.equal(first.ok, true, first.log);
            assert.ok(first.module && first.module.length > 100);
            const info = readWasmInfo(first.module!);
            assert.equal(info.hasDylink, true);
            assert.ok(info.imports.some((i) => i.name === "__memory_base"));

            const second = await compiler.compile([{ path: "src/game.cpp", content: GAME }]);
            assert.equal(second.ok, true);
            assert.equal(second.cachedUnits, 1);
            assert.equal(second.compiledUnits, 0);
            const forced = await compiler.compile([{ path: "src/game.cpp", content: GAME }], { noCache: true });
            assert.equal(forced.ok, true);
            assert.equal(forced.cachedUnits, 0);
            assert.equal(forced.compiledUnits, 1);
            // Another engine release never takes this release's objects, even with the same headers.
            const next = new GameCompiler({
                emsdkDir: emsdk!, sdkDir, workRoot: path.join(work, "jobs"), cacheDir: path.join(work, "cache"),
                compileTimeoutMs: 120_000, linkTimeoutMs: 120_000, maxModuleBytes: 8 * 1024 * 1024, engineVersion: "99.0.0",
            });
            await next.init();
            assert.notEqual(next.id, compiler.id);
            assert.equal((await next.compile([{ path: "src/game.cpp", content: GAME }])).compiledUnits, 1);

            const broken = await compiler.compile([{ path: "src/game.cpp", content: GAME.replace("speeds.push_back(m.speed);", "speeds.push_back(m.speed)") }]);
            assert.equal(broken.ok, false);
            const error = broken.diagnostics.find((d) => d.severity === "error");
            assert.equal(error?.file, "src/game.cpp");
            assert.ok((error?.line ?? 0) > 10);
            assert.doesNotMatch(broken.log, new RegExp(work.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")));

            const template = await compiler.compile([{ path: "src/game.cpp", content: await readFile(path.join(sdkDir, "templates", "game.cpp"), "utf8") }]);
            assert.equal(template.ok, true, template.log);
            assert.equal(template.diagnostics.filter((d) => d.severity === "warning").length, 0, template.log);

            const library = await compiler.compile([{ path: "src/game.cpp", content: GAME.replace("speeds.push_back(m.speed);", "speeds.push_back(m.speed); vt::Log(\"%s\", std::to_string(speeds.size()).c_str());").replace("#include <vector>", "#include <vector>\n#include <string>") }]);
            assert.equal(library.ok, false);
            assert.match(library.log, /std::.*to_string.*vt::String/s);
        } finally {
            await rm(work, { recursive: true, force: true });
        }
    });
});
