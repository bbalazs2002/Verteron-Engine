// The verdict over all results and the plain-text report (for bug reports). No DOM access.

import { type Check, type CheckResult, GROUP_TITLES } from "./types.js";

export type Verdict = "ready" | "limited" | "blocked";

export interface Outcome {
    check: Check;
    result: CheckResult;
}

export const VERDICT_TEXT: Record<Verdict, string> = {
    ready: "Your browser can run the Verteron editor.",
    limited: "Your browser can run the Verteron editor, with limitations.",
    blocked: "Your browser cannot run the Verteron editor.",
};

const STATUS_TEXT = { ok: "OK", warn: "WARNING", missing: "MISSING" } as const;

// Blocked if anything required is missing; limited if a required check only warns or an optional one fails.
export function verdictOf(outcomes: readonly Outcome[]): Verdict {
    if (outcomes.some((o) => o.check.requirement === "required" && o.result.status === "missing")) return "blocked";
    if (outcomes.some((o) => o.result.status !== "ok")) return "limited";
    return "ready";
}

export interface Environment {
    engineVersion: string;
    userAgent: string;
    platform: string;
    date: string;
}

export function plainTextReport(outcomes: readonly Outcome[], env: Environment): string {
    const lines = [
        "Verteron browser check",
        `Result: ${VERDICT_TEXT[verdictOf(outcomes)]}`,
        `Verteron Engine: ${env.engineVersion}`,
        `Browser: ${env.userAgent}`,
        `Platform: ${env.platform}`,
        `Date: ${env.date}`,
    ];
    let group = "";
    for (const { check, result } of outcomes) {
        if (check.group !== group) {
            group = check.group;
            lines.push("", `== ${GROUP_TITLES[check.group]} ==`);
        }
        lines.push(`[${STATUS_TEXT[result.status]}] ${check.title} (${check.requirement}): ${result.summary}`);
        for (const fact of result.facts ?? []) lines.push(`    ${fact.label}: ${fact.value}`);
    }
    return lines.join("\n") + "\n";
}
