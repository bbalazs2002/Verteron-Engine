// What game code the compiler service accepts (Architecture 11.3). The sources come from users, so the
// compiler must not become a way to read the compiler container's files, to reach the host or to produce a
// module that imports more than the engine allows. Layers:
//   1. file names and sizes (this file);
//   2. a scan of every file for constructs that could do any of that (this file): computed or absolute
//      includes, file-reading directives (#embed, #pragma ... dependency), inline assembly, Emscripten's JS
//      bridges, custom import/export names, thread-local storage, token pasting (which could assemble any
//      of these out of harmless pieces);
//   3. restricted compiler flags (no standard include paths, only the SDK and the libc/libc++ headers);
//   4. the import check of the linked module against sdk/module-imports.txt (imports.ts), done again by
//      the engine when it loads the module.
// The scan works on tokens with comments and string literals removed, after line splices are joined, so
// "as" + "m" tricks in comments or strings do not hide anything and cannot cause false alarms.

export interface SourceFile {
    path: string; // project-relative, e.g. "src/game.cpp"
    content: string;
}

export interface PolicyIssue {
    file: string;
    line: number;
    message: string;
}

export const SOURCE_LIMITS = {
    maxFiles: 64,
    maxFileBytes: 256 * 1024,
    maxTotalBytes: 1024 * 1024,
    maxPathLength: 160,
} as const;

const SOURCE_EXTENSIONS = [".cpp", ".cc", ".cxx", ".h", ".hpp", ".hh", ".inl"];
const UNIT_EXTENSIONS = [".cpp", ".cc", ".cxx"];
const PATH_PATTERN = /^src\/(?:[A-Za-z0-9_-][A-Za-z0-9_.-]*\/)*[A-Za-z0-9_-][A-Za-z0-9_.-]*$/;

export function isSourcePath(path: string): boolean {
    return PATH_PATTERN.test(path) && !path.includes("..") && SOURCE_EXTENSIONS.some((ext) => path.endsWith(ext));
}

export function isTranslationUnit(path: string): boolean {
    return UNIT_EXTENSIONS.some((ext) => path.endsWith(ext));
}

// Identifiers that are never allowed in game code.
const FORBIDDEN_IDENTIFIERS = new Map<string, string>([
    ["asm", "inline assembly is not allowed"],
    ["__asm", "inline assembly is not allowed"],
    ["__asm__", "inline assembly is not allowed"],
    ["_Pragma", "_Pragma is not allowed (use #pragma once only)"],
    ["__pragma", "__pragma is not allowed"],
    ["thread_local", "thread-local storage is not supported in game modules"],
    ["_Thread_local", "thread-local storage is not supported in game modules"],
    ["__thread", "thread-local storage is not supported in game modules"],
    ["import_module", "custom import modules are not allowed"],
    ["__import_module__", "custom import modules are not allowed"],
    ["import_name", "custom import names are not allowed"],
    ["__import_name__", "custom import names are not allowed"],
    ["export_name", "custom export names are not allowed"],
    ["__export_name__", "custom export names are not allowed"],
    ["__has_embed", "#embed is not allowed"],
    ["__has_include", "__has_include is not allowed in game code"],
    ["__has_include_next", "__has_include_next is not allowed in game code"],
    ["__builtin_wasm_table_set", "function table access is reserved for the engine"],
    ["__builtin_wasm_table_get", "function table access is reserved for the engine"],
    ["__builtin_wasm_table_grow", "function table access is reserved for the engine"],
    ["__builtin_wasm_table_fill", "function table access is reserved for the engine"],
    ["__builtin_wasm_table_copy", "function table access is reserved for the engine"],
    ["__builtin_wasm_table_size", "function table access is reserved for the engine"],
]);
const FORBIDDEN_PREFIXES: Array<[string, string]> = [
    ["EM_JS", "Emscripten's JavaScript bridge is not available to game code"],
    ["EM_ASM", "Emscripten's JavaScript bridge is not available to game code"],
    ["EM_IMPORT", "custom imports are not allowed"],
    ["EMSCRIPTEN_", "Emscripten APIs are not available to game code; use the Verteron SDK"],
    ["emscripten_", "Emscripten APIs are not available to game code; use the Verteron SDK"],
];

const ALLOWED_DIRECTIVES = new Set([
    "include", "define", "undef", "if", "ifdef", "ifndef", "elif", "elifdef", "elifndef", "else", "endif",
    "error", "warning", "pragma", "",
]);

// Headers of the platform that game code must not include (Emscripten, WASI, POSIX I/O and threads).
const FORBIDDEN_HEADER_PREFIXES = ["emscripten", "wasi/", "sys/", "pthread", "unistd", "fcntl", "dirent", "dlfcn",
    "threads.h", "thread", "stdatomic", "fstream", "iostream", "filesystem", "__"];

export function validateFiles(files: SourceFile[]): PolicyIssue[] {
    const issues: PolicyIssue[] = [];
    if (files.length === 0) {
        issues.push({ file: "", line: 0, message: "no source files under src/" });
        return issues;
    }
    if (files.length > SOURCE_LIMITS.maxFiles) {
        issues.push({ file: "", line: 0, message: `too many source files (${files.length}, at most ${SOURCE_LIMITS.maxFiles})` });
        return issues;
    }
    const seen = new Set<string>();
    let total = 0;
    let units = 0;
    for (const file of files) {
        if (typeof file.path !== "string" || typeof file.content !== "string") {
            issues.push({ file: "", line: 0, message: "malformed source file entry" });
            continue;
        }
        if (file.path.length > SOURCE_LIMITS.maxPathLength || !isSourcePath(file.path)) {
            issues.push({ file: file.path.slice(0, SOURCE_LIMITS.maxPathLength), line: 0, message: "not an allowed source file name (src/**/*.cpp, .h, ...)" });
            continue;
        }
        const lower = file.path.toLowerCase();
        if (seen.has(lower)) {
            issues.push({ file: file.path, line: 0, message: "duplicate file name (names are case-insensitive)" });
            continue;
        }
        seen.add(lower);
        const bytes = Buffer.byteLength(file.content, "utf8");
        if (bytes > SOURCE_LIMITS.maxFileBytes) {
            issues.push({ file: file.path, line: 0, message: `file too large (${bytes} bytes, at most ${SOURCE_LIMITS.maxFileBytes})` });
        }
        if (file.content.includes("\0")) {
            issues.push({ file: file.path, line: 0, message: "file contains NUL characters" });
        }
        total += bytes;
        units += isTranslationUnit(file.path) ? 1 : 0;
    }
    if (total > SOURCE_LIMITS.maxTotalBytes) {
        issues.push({ file: "", line: 0, message: `sources too large (${total} bytes, at most ${SOURCE_LIMITS.maxTotalBytes})` });
    }
    if (units === 0 && issues.length === 0) {
        issues.push({ file: "", line: 0, message: "no .cpp file under src/" });
    }
    for (const file of files) {
        if (issues.length > 50) break;
        if (typeof file.content === "string" && typeof file.path === "string" && isSourcePath(file.path)) {
            issues.push(...scanSource(file.path, file.content, seen));
        }
    }
    return issues;
}

interface Token {
    text: string;
    line: number;
    kind: "identifier" | "string" | "punct" | "number" | "header";
}

// Joins line splices and records, for every character of the result, its original line.
function joinSplices(content: string): { text: string; lines: number[] } {
    let text = "";
    const lines: number[] = [];
    let line = 1;
    for (let i = 0; i < content.length; i++) {
        const c = content[i]!;
        if (c === "\\") {
            let j = i + 1;
            if (content[j] === "\r") j++;
            if (content[j] === "\n") {
                line++;
                i = j;
                continue;
            }
        }
        text += c;
        lines.push(line);
        if (c === "\n") line++;
    }
    return { text, lines };
}

// Splits a source file into logical lines of tokens (directive lines keep their own list).
function tokenize(content: string): Array<{ directive: boolean; tokens: Token[]; line: number }> {
    const { text, lines } = joinSplices(content);
    const result: Array<{ directive: boolean; tokens: Token[]; line: number }> = [];
    let current: { directive: boolean; tokens: Token[]; line: number } = { directive: false, tokens: [], line: 1 };
    let atLineStart = true;
    let i = 0;
    const push = (token: Token): void => {
        current.tokens.push(token);
    };
    const newLine = (at: number): void => {
        if (current.tokens.length > 0 || current.directive) result.push(current);
        current = { directive: false, tokens: [], line: lines[at] ?? 1 };
        atLineStart = true;
    };
    while (i < text.length) {
        const c = text[i]!;
        const lineOf = lines[i] ?? 1;
        if (c === "\n") {
            newLine(i + 1);
            i++;
            continue;
        }
        if (c === " " || c === "\t" || c === "\r" || c === "\f" || c === "\v") {
            i++;
            continue;
        }
        if (c === "/" && text[i + 1] === "/") {
            while (i < text.length && text[i] !== "\n") i++;
            continue;
        }
        if (c === "/" && text[i + 1] === "*") {
            const end = text.indexOf("*/", i + 2);
            const stop = end < 0 ? text.length : end + 2;
            // A block comment spanning lines ends a directive line only at the real newline after it.
            i = stop;
            continue;
        }
        if (atLineStart && c === "#") {
            current.directive = true;
            current.line = lineOf;
            atLineStart = false;
            i++;
            continue;
        }
        atLineStart = false;
        // Header names after #include: <...> stays one token.
        if (c === "<" && current.directive && current.tokens.length === 1 && current.tokens[0]!.text === "include") {
            const end = text.indexOf(">", i + 1);
            const newline = text.indexOf("\n", i + 1);
            const stop = end < 0 || (newline >= 0 && newline < end) ? -1 : end;
            if (stop > 0) {
                push({ text: text.slice(i + 1, stop), line: lineOf, kind: "header" });
                i = stop + 1;
                continue;
            }
        }
        // Raw strings: R"delim( ... )delim" (with an optional u8/u/U/L prefix before R).
        const raw = /^(?:u8|u|U|L)?R"([^()\\\s]{0,16})\(/.exec(text.slice(i, i + 24));
        if (raw && (i === 0 || !/[A-Za-z0-9_]/.test(text[i - 1]!))) {
            const terminator = `)${raw[1]}"`;
            const end = text.indexOf(terminator, i + raw[0].length);
            const stop = end < 0 ? text.length : end + terminator.length;
            push({ text: text.slice(i, stop), line: lineOf, kind: "string" });
            i = stop;
            continue;
        }
        if (c === '"' || c === "'") {
            let j = i + 1;
            while (j < text.length && text[j] !== c && text[j] !== "\n") {
                j += text[j] === "\\" ? 2 : 1;
            }
            push({ text: text.slice(i, Math.min(j + 1, text.length)), line: lineOf, kind: "string" });
            i = j + 1;
            continue;
        }
        if (/[A-Za-z_$]/.test(c)) {
            let j = i + 1;
            while (j < text.length && /[A-Za-z0-9_$]/.test(text[j]!)) j++;
            push({ text: text.slice(i, j), line: lineOf, kind: "identifier" });
            i = j;
            continue;
        }
        if (/[0-9]/.test(c)) {
            let j = i + 1;
            while (j < text.length && /[A-Za-z0-9_.']/.test(text[j]!)) j++;
            push({ text: text.slice(i, j), line: lineOf, kind: "number" });
            i = j;
            continue;
        }
        push({ text: c, line: lineOf, kind: "punct" });
        i++;
    }
    newLine(text.length);
    return result;
}

function checkInclude(file: string, tokens: Token[], line: number, known: Set<string>): PolicyIssue | null {
    const target = tokens[1];
    if (!target || tokens.length !== 2 || (target.kind !== "header" && target.kind !== "string")) {
        return { file, line, message: "#include must name a file directly (\"file.h\" or <header>), not through a macro" };
    }
    if (target.kind === "string") {
        const name = target.text.slice(1, -1);
        if (!/^(?:[A-Za-z0-9_-][A-Za-z0-9_.-]*\/)*[A-Za-z0-9_-][A-Za-z0-9_.-]*$/.test(name) || name.includes("..")) {
            return { file, line, message: `#include "${name}": only project files under src/ (no absolute paths or '..')` };
        }
        // Quoted includes resolve next to the including file or from src/.
        const dir = file.slice(0, file.lastIndexOf("/") + 1);
        if (!known.has((dir + name).toLowerCase()) && !known.has(("src/" + name).toLowerCase())) {
            if (name.startsWith("verteron/")) return null; // the SDK, also reachable with quotes
            return { file, line, message: `#include "${name}": no such file in src/` };
        }
        return null;
    }
    const header = target.text.trim();
    if (!/^[A-Za-z0-9_][A-Za-z0-9_./+-]*$/.test(header) || header.includes("..") || header.startsWith("/")) {
        return { file, line, message: `#include <${header}>: not an allowed header name` };
    }
    for (const prefix of FORBIDDEN_HEADER_PREFIXES) {
        if (header.startsWith(prefix)) {
            return { file, line, message: `#include <${header}>: this header is not available to game code` };
        }
    }
    return null;
}

export function scanSource(file: string, content: string, knownPathsLower: Set<string>): PolicyIssue[] {
    const issues: PolicyIssue[] = [];
    for (const logical of tokenize(content)) {
        const tokens = logical.tokens;
        if (logical.directive) {
            const name = tokens[0]?.text ?? "";
            if (!ALLOWED_DIRECTIVES.has(name) || (tokens[0] && tokens[0].kind !== "identifier")) {
                issues.push({ file, line: logical.line, message: `#${name} is not allowed in game code` });
                continue;
            }
            if (name === "include") {
                const issue = checkInclude(file, tokens, logical.line, knownPathsLower);
                if (issue) issues.push(issue);
                continue;
            }
            if (name === "define") {
                // Token pasting could assemble a forbidden identifier (_Pragma, asm, ...) the scan cannot see.
                const pasted = tokens.some((t, k) => t.text === "#" && tokens[k + 1]?.text === "#");
                if (pasted) {
                    issues.push({ file, line: logical.line, message: "token pasting (##) is not allowed in game code" });
                    continue;
                }
            }
            if (name === "pragma") {
                const args = tokens.slice(1).map((t) => t.text).join(" ");
                if (args !== "once") {
                    issues.push({ file, line: logical.line, message: `#pragma ${args}: only '#pragma once' is allowed` });
                }
                continue;
            }
        }
        for (const token of tokens) {
            if (token.kind !== "identifier") continue;
            const reason = FORBIDDEN_IDENTIFIERS.get(token.text) ??
                FORBIDDEN_PREFIXES.find(([prefix]) => token.text.startsWith(prefix))?.[1];
            if (reason) {
                issues.push({ file, line: token.line, message: `'${token.text}': ${reason}` });
            }
        }
        if (issues.length > 50) break;
    }
    return issues;
}
