// Turns compiler output (clang's "file:line:column: severity: message") into structured diagnostics with
// project paths, and keeps the log free of the service's own directories.

export interface Diagnostic {
    file: string;
    line: number;
    column: number;
    severity: "error" | "warning" | "note";
    message: string;
}

const LINE = /^(.+?):(\d+):(\d+): (fatal error|error|warning|note): (.*)$/;

// `workDir` is the job's directory (sources at <workDir>/src/...); paths outside it are shown as given
// relative to the SDK or the system headers, never as absolute paths of the compiler container.
export function parseDiagnostics(output: string, workDir: string, sdkDir: string): Diagnostic[] {
    const result: Diagnostic[] = [];
    for (const raw of output.split("\n")) {
        const match = LINE.exec(raw.trimEnd());
        if (!match) continue;
        const severity = match[4] === "fatal error" ? "error" : (match[4] as Diagnostic["severity"]);
        result.push({
            file: projectPath(match[1]!, workDir, sdkDir),
            line: Number(match[2]),
            column: Number(match[3]),
            severity,
            message: match[5]!.slice(0, 2000),
        });
        if (result.length >= 200) break;
    }
    return result;
}

export function projectPath(path: string, workDir: string, sdkDir: string): string {
    const prefix = workDir.endsWith("/") ? workDir : workDir + "/";
    if (path.startsWith(prefix)) return path.slice(prefix.length);
    const sdk = sdkDir.endsWith("/") ? sdkDir : sdkDir + "/";
    if (path.startsWith(sdk)) return "<sdk>/" + path.slice(sdk.length);
    const system = path.lastIndexOf("/include/");
    if (path.startsWith("/") && system >= 0) return "<system>/" + path.slice(system + "/include/".length);
    return path.startsWith("/") ? "<system>" : path;
}

// Rewrites absolute paths in a log the same way, and bounds its size.
export function cleanLog(log: string, workDir: string, sdkDir: string, maxBytes = 64 * 1024): string {
    const prefix = workDir.endsWith("/") ? workDir : workDir + "/";
    const sdk = sdkDir.endsWith("/") ? sdkDir : sdkDir + "/";
    let text = log.split(prefix).join("").split(sdk).join("<sdk>/");
    text = text.replace(/\/[^\s:'"]*\/include\//g, "<system>/");
    if (Buffer.byteLength(text, "utf8") > maxBytes) {
        text = text.slice(0, maxBytes) + "\n... (log truncated)";
    }
    return text;
}
