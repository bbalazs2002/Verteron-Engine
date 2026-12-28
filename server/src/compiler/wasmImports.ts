// Reads a WebAssembly module's imports and checks them against the engine's allowlist
// (sdk/module-imports.txt). The engine checks again when it loads the module; doing it here turns a
// load failure into a build error that names the C++ function the game code used.

import { readFileSync } from "node:fs";

export interface WasmImport {
    module: string;
    name: string;
    kind: "function" | "table" | "memory" | "global" | "tag";
}

export interface WasmInfo {
    imports: WasmImport[];
    hasDylink: boolean;
}

const KINDS: WasmImport["kind"][] = ["function", "table", "memory", "global", "tag"];

class Reader {
    offset = 0;
    constructor(private readonly bytes: Uint8Array) {}
    get done(): boolean {
        return this.offset >= this.bytes.length;
    }
    u8(): number {
        if (this.offset >= this.bytes.length) throw new Error("truncated module");
        return this.bytes[this.offset++]!;
    }
    leb(): number {
        let result = 0;
        let shift = 0;
        for (;;) {
            const byte = this.u8();
            result += (byte & 0x7f) * 2 ** shift;
            if ((byte & 0x80) === 0) return result;
            shift += 7;
            if (shift > 35) throw new Error("malformed LEB128");
        }
    }
    name(): string {
        const length = this.leb();
        if (this.offset + length > this.bytes.length) throw new Error("truncated name");
        const text = new TextDecoder("utf-8", { fatal: true }).decode(this.bytes.subarray(this.offset, this.offset + length));
        this.offset += length;
        return text;
    }
    skipLimits(): void {
        const flags = this.u8();
        this.leb();
        if (flags & 1) this.leb();
    }
}

export function readWasmInfo(bytes: Uint8Array): WasmInfo {
    if (bytes.length < 8 || bytes[0] !== 0 || bytes[1] !== 0x61 || bytes[2] !== 0x73 || bytes[3] !== 0x6d) {
        throw new Error("not a WebAssembly module");
    }
    const reader = new Reader(bytes);
    reader.offset = 8;
    const info: WasmInfo = { imports: [], hasDylink: false };
    while (!reader.done) {
        const id = reader.u8();
        const size = reader.leb();
        const end = reader.offset + size;
        if (end > bytes.length) throw new Error("truncated section");
        if (id === 0) {
            const name = reader.name();
            if (name === "dylink.0") info.hasDylink = true;
        } else if (id === 2) {
            const count = reader.leb();
            for (let i = 0; i < count; i++) {
                const module = reader.name();
                const name = reader.name();
                const kindByte = reader.u8();
                const kind = KINDS[kindByte];
                if (!kind) throw new Error(`unknown import kind ${kindByte}`);
                switch (kind) {
                    case "function": reader.leb(); break;
                    case "table": reader.u8(); reader.skipLimits(); break;
                    case "memory": reader.skipLimits(); break;
                    case "global": reader.u8(); reader.u8(); break;
                    case "tag": reader.u8(); reader.leb(); break;
                }
                info.imports.push({ module, name, kind });
            }
        }
        reader.offset = end;
    }
    return info;
}

export function loadAllowedImports(path: string): Set<string> {
    const names = new Set<string>();
    for (const raw of readFileSync(path, "utf8").split("\n")) {
        const line = raw.trim();
        if (line === "" || line.startsWith("#")) continue;
        if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(line)) throw new Error(`${path}: not a symbol name: ${line}`);
        names.add(line);
    }
    return names;
}

const ALLOWED_GLOBALS = new Set(["__memory_base", "__table_base", "__stack_pointer", "__memory_base32", "__table_base32"]);

// Returns the imports the engine would refuse (empty: the module is acceptable).
export function disallowedImports(info: WasmInfo, allowed: Set<string>): WasmImport[] {
    return info.imports.filter((item) => {
        if (item.module !== "env") return true;
        switch (item.kind) {
            case "function": return !allowed.has(item.name);
            case "memory": return item.name !== "memory";
            case "table": return item.name !== "__indirect_function_table";
            case "global": return !ALLOWED_GLOBALS.has(item.name);
            default: return true;
        }
    });
}

// Advice for library functions that game code reaches through header-only looking code.
export function importHint(demangled: string): string {
    if (/std::__\w+::__sort</.test(demangled) || /std::__2::__sort</.test(demangled)) {
        return "std::sort on built-in types with the default comparison lives in the C++ library; pass a lambda comparator";
    }
    if (/basic_string|to_string/.test(demangled)) {
        return "std::string lives in the C++ library; use vt::String<N> from the SDK";
    }
    if (/__next_prime|unordered_/.test(demangled)) {
        return "std::unordered_map/set need the C++ library; use std::vector or a sorted array";
    }
    if (/printf|puts|fopen|fwrite|stdout|stderr|cout/.test(demangled)) {
        return "use vt::Log for output";
    }
    if (/__cxa_guard|__cxa_throw|__cxa_allocate_exception/.test(demangled)) {
        return "exceptions and thread-safe statics are not available";
    }
    if (/pthread|mutex|thread/.test(demangled)) {
        return "game systems run on one thread; threads are not available";
    }
    return "not provided by the engine (see the SDK's list of available functions)";
}
