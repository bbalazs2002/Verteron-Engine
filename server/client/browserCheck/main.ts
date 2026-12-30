// Entry of the browser check page (/browser-check): runs every check in order, shows each result as it
// arrives, then the verdict and the plain-text report with a copy button.

import { apiChecks } from "./apiChecks.js";
import { type Outcome, plainTextReport, verdictOf } from "./report.js";
import type { Check, CheckResult } from "./types.js";
import { BrowserCheckView } from "./view.js";
import { wasmChecks } from "./wasmChecks.js";
import { webGpuChecks } from "./webgpuChecks.js";

function allChecks(): Check[] {
    return [...webGpuChecks(), ...wasmChecks(), ...apiChecks()];
}

async function runCheck(check: Check): Promise<CheckResult> {
    try {
        return await check.run();
    } catch (error) {
        return { status: "missing", summary: `The check itself failed: ${error instanceof Error ? error.message : String(error)}` };
    }
}

function platformText(): string {
    const data = (navigator as Navigator & { userAgentData?: { platform?: string; mobile?: boolean } }).userAgentData;
    const parts = [data?.platform || navigator.platform || "unknown"];
    if (data?.mobile) parts.push("mobile");
    const memory = (navigator as Navigator & { deviceMemory?: number }).deviceMemory;
    if (memory) parts.push(`~${memory} GB memory`);
    if (navigator.hardwareConcurrency) parts.push(`${navigator.hardwareConcurrency} logical processors`);
    return parts.join(", ");
}

async function copyText(text: string): Promise<boolean> {
    try {
        await navigator.clipboard.writeText(text);
        return true;
    } catch {
        return false;
    }
}

async function start(root: HTMLElement): Promise<void> {
    const find = (selector: string): HTMLElement => {
        const node = root.querySelector<HTMLElement>(selector);
        if (!node) throw new Error(`browser check: ${selector} is missing from the page`);
        return node;
    };
    const summary = find(".check-summary");
    const copy = find("#copy-report") as HTMLButtonElement;
    const reportBox = find(".check-report") as HTMLDetailsElement;
    const view = new BrowserCheckView(find("#check-groups"), summary, find(".check-summary-text"), find("#check-report-text"));

    const checks = allChecks();
    view.build(checks);
    const outcomes: Outcome[] = [];
    for (const check of checks) {
        const result = await runCheck(check);
        outcomes.push({ check, result });
        view.show(check, result);
    }

    const report = plainTextReport(outcomes, {
        engineVersion: root.dataset["version"] ?? "unknown",
        userAgent: navigator.userAgent,
        platform: platformText(),
        date: new Date().toISOString(),
    });
    view.finish(verdictOf(outcomes), outcomes, report);
    copy.disabled = false;
    copy.addEventListener("click", async () => {
        if (await copyText(report)) {
            copy.textContent = "Copied";
            setTimeout(() => (copy.textContent = "Copy report"), 2000);
        } else {
            // No clipboard access: show the report so it can be selected by hand.
            reportBox.open = true;
            const selection = window.getSelection();
            selection?.selectAllChildren(find("#check-report-text"));
        }
    });
}

const root = document.getElementById("browser-check");
if (root) void start(root);
