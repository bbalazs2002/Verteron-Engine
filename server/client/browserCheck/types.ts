// The browser check's model: a check is a small self-contained unit that probes one capability and reports
// a status; rendering (view.ts) and the plain-text report (report.ts) only read these results.

export type CheckStatus = "ok" | "warn" | "missing";

// Required: the editor does not start without it. Optional: one feature is unavailable without it.
export type Requirement = "required" | "optional";

export type CheckGroup = "graphics" | "wasm" | "browser";

export interface Fact {
    label: string;
    value: string;
}

export interface CheckResult {
    status: CheckStatus;
    // One sentence: what was found.
    summary: string;
    // Measured values (adapter, limits, ...), shown in monospace.
    facts?: Fact[];
    // What to do when the status is not ok.
    help?: string;
}

export interface Check {
    id: string;
    group: CheckGroup;
    title: string;
    requirement: Requirement;
    // The engine or editor feature that needs it.
    enables: string;
    run(): Promise<CheckResult>;
}

export const GROUP_TITLES: Record<CheckGroup, string> = {
    graphics: "Graphics (WebGPU)",
    wasm: "WebAssembly",
    browser: "Browser features",
};
