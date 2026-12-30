// Renders the checks into the page (views/browser-check.ejs). Only textContent is used, so measured values
// (adapter names, error messages) can never inject markup.

import { type Outcome, type Verdict, VERDICT_TEXT } from "./report.js";
import { type Check, type CheckGroup, type CheckResult, GROUP_TITLES } from "./types.js";

const STATUS_LABEL = { pending: "Checking", ok: "OK", warn: "Warning", missing: "Missing" } as const;

function element<K extends keyof HTMLElementTagNameMap>(tag: K, className: string, text?: string): HTMLElementTagNameMap[K] {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
}

class CheckRow {
    readonly root = element("li", "check-row");
    private readonly status = element("span", "check-status");
    private readonly body = element("div", "check-body");
    private readonly detail = element("div", "check-detail");

    constructor(check: Check) {
        const head = element("div", "check-head");
        head.append(element("span", "check-title", check.title), element("span", `check-req ${check.requirement}`, check.requirement === "required" ? "Required" : "Optional"));
        this.body.append(head, element("p", "check-enables", `Needed for ${check.enables}.`), this.detail);
        this.root.append(this.status, this.body);
        this.setPending();
    }

    setPending(): void {
        this.root.dataset["status"] = "pending";
        this.status.textContent = STATUS_LABEL.pending;
        this.detail.replaceChildren();
    }

    show(result: CheckResult): void {
        this.root.dataset["status"] = result.status;
        this.status.textContent = STATUS_LABEL[result.status];
        const parts: HTMLElement[] = [element("p", "check-result", result.summary)];
        if (result.facts?.length) {
            const list = element("dl", "check-facts");
            for (const fact of result.facts) list.append(element("dt", "", fact.label), element("dd", "", fact.value));
            parts.push(list);
        }
        if (result.help && result.status !== "ok") parts.push(element("p", "check-help", result.help));
        this.detail.replaceChildren(...parts);
    }
}

export class BrowserCheckView {
    private readonly rows = new Map<string, CheckRow>();

    constructor(
        private readonly groups: HTMLElement,
        private readonly summary: HTMLElement,
        private readonly summaryText: HTMLElement,
        private readonly reportText: HTMLElement,
    ) {}

    build(checks: readonly Check[]): void {
        const lists = new Map<CheckGroup, HTMLUListElement>();
        for (const check of checks) {
            let list = lists.get(check.group);
            if (!list) {
                const section = element("section", "check-group");
                list = element("ul", "check-list");
                section.append(element("h2", "", GROUP_TITLES[check.group]), list);
                this.groups.append(section);
                lists.set(check.group, list);
            }
            const row = new CheckRow(check);
            this.rows.set(check.id, row);
            list.append(row.root);
        }
    }

    show(check: Check, result: CheckResult): void {
        this.rows.get(check.id)?.show(result);
    }

    finish(verdict: Verdict, outcomes: readonly Outcome[], report: string): void {
        this.summary.dataset["verdict"] = verdict;
        const failed = outcomes.filter((o) => o.result.status !== "ok").length;
        this.summaryText.textContent = failed ? `${VERDICT_TEXT[verdict]} ${failed} of ${outcomes.length} checks need attention.` : VERDICT_TEXT[verdict];
        this.reportText.textContent = report;
    }
}
