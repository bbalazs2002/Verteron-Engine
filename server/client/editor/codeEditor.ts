// The built-in code editor: a Monaco window over the canvas for one project file at a time. Ctrl+S (or
// Save) writes the working copy; the editor then mirrors it to the local folder and the engine reloads
// what depends on it. The window moves by its title bar, resizes from every edge and corner, and goes
// full screen (the Fullscreen API, or the whole browser window where that is unavailable).

import type * as MonacoApi from "monaco-editor/editor/editor.api";

import type { WorkingCopy } from "./workingCopy.js";

type Monaco = typeof MonacoApi;

declare global {
    interface Window {
        MonacoEnvironment?: { getWorker(workerId: string, label: string): Worker };
    }
}

let loading: Promise<Monaco> | null = null;

function loadMonaco(staticBase: string): Promise<Monaco> {
    loading ??= (async () => {
        window.MonacoEnvironment = { getWorker: () => new Worker(`${staticBase}/js/monaco/editor.worker.js`) };
        const css = document.createElement("link");
        css.rel = "stylesheet";
        css.href = `${staticBase}/js/monaco/monacoEntry.css`;
        document.head.appendChild(css);
        const url = `${staticBase}/js/monaco/monacoEntry.js`; // loaded at run time, not bundled
        const module = (await import(url)) as { monaco: Monaco };
        const monaco = module.monaco;
        monaco.editor.defineTheme("verteron", {
            base: "vs-dark",
            inherit: true,
            rules: [
                { token: "keyword", foreground: "9a8df7" },
                { token: "type", foreground: "38bdf8" },
                { token: "number", foreground: "eab308" },
                { token: "string", foreground: "eab308" },
                { token: "comment", foreground: "64708a", fontStyle: "italic" },
                { token: "annotation", foreground: "38bdf8" },
            ],
            colors: {
                "editor.background": "#0b0d12",
                "editor.foreground": "#f1f5f9",
                "editorLineNumber.foreground": "#64708a",
                "editorLineNumber.activeForeground": "#fbbf24",
                "editorCursor.foreground": "#f59e0b",
                "editor.selectionBackground": "#f59e0b33",
                "editor.lineHighlightBackground": "#121620",
                "editorWidget.background": "#1a2030",
                "editorWidget.border": "#273046",
            },
        });
        return monaco;
    })();
    return loading;
}

function languageOf(path: string): string {
    const extension = path.slice(path.lastIndexOf(".") + 1).toLowerCase();
    if (extension === "wgsl") return "wgsl";
    if (["cpp", "cc", "c", "h", "hpp"].includes(extension)) return "cpp";
    return "plaintext";
}

// Tabler icons (MIT), the set the editor's icon font is built from.
const ICON = {
    save: '<path d="M6 4h10l4 4v10a2 2 0 0 1 -2 2h-12a2 2 0 0 1 -2 -2v-12a2 2 0 0 1 2 -2"/><path d="M10 14a2 2 0 1 0 4 0a2 2 0 1 0 -4 0"/><path d="M14 4v4h-6v-4"/>',
    maximize: '<path d="M4 8v-2a2 2 0 0 1 2 -2h2"/><path d="M4 16v2a2 2 0 0 0 2 2h2"/><path d="M16 4h2a2 2 0 0 1 2 2v2"/><path d="M16 20h2a2 2 0 0 0 2 -2v-2"/>',
    minimize: '<path d="M15 19v-2a2 2 0 0 1 2 -2h2"/><path d="M15 5v2a2 2 0 0 0 2 2h2"/><path d="M5 15h2a2 2 0 0 1 2 2v2"/><path d="M5 9h2a2 2 0 0 0 2 -2v-2"/>',
    close: '<path d="M18 6l-12 12"/><path d="M6 6l12 12"/>',
};
const svg = (paths: string): string =>
    `<svg viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${paths}</svg>`;

const MIN_WIDTH = 360;
const MIN_HEIGHT = 200;
const HEADER = 36;
const EDGES = ["n", "s", "e", "w", "ne", "nw", "se", "sw"] as const;
type Edge = (typeof EDGES)[number];
interface Rect { x: number; y: number; w: number; h: number }

const STYLE = `
#vt-code { position: fixed; z-index: 30; display: flex; flex-direction: column; min-width: ${MIN_WIDTH}px; min-height: ${MIN_HEIGHT}px;
  border: 1px solid var(--verteron-border, #273046); border-top: 2px solid var(--verteron-beam, #f59e0b);
  border-radius: 8px; background: var(--verteron-surface, #121620); box-shadow: 0 24px 60px rgba(0,0,0,.55); }
#vt-code.full { inset: 0 !important; width: auto !important; height: auto !important; border-radius: 0; }
#vt-code header { display: flex; align-items: center; gap: 6px; height: ${HEADER}px; padding: 0 6px 0 14px; cursor: move;
  user-select: none; touch-action: none; border-bottom: 1px solid var(--verteron-border, #273046);
  font: 12px var(--font-mono, monospace); color: #9aa6bd; }
#vt-code.full header { cursor: default; }
#vt-code header .path { flex: 1; color: #f1f5f9; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
#vt-code header .dirty { color: #fbbf24; }
#vt-code header button { display: inline-flex; align-items: center; justify-content: center; width: 28px; height: 26px;
  padding: 0; border-radius: 6px; cursor: pointer; border: 1px solid transparent; background: transparent; color: #9aa6bd; }
#vt-code header button:hover { background: #1a2030; border-color: #273046; color: #f1f5f9; }
#vt-code header button.primary { color: #f59e0b; }
#vt-code header button.primary:hover { color: #fbbf24; }
#vt-code header button.danger:hover { color: #fca5a5; border-color: rgba(239,68,68,.5); }
#vt-code .grip { position: absolute; z-index: 2; touch-action: none; }
#vt-code.full .grip { display: none; }
#vt-code .grip.n, #vt-code .grip.s { left: 8px; right: 8px; height: 6px; cursor: ns-resize; }
#vt-code .grip.e, #vt-code .grip.w { top: 8px; bottom: 8px; width: 6px; cursor: ew-resize; }
#vt-code .grip.n { top: -3px; } #vt-code .grip.s { bottom: -3px; }
#vt-code .grip.e { right: -3px; } #vt-code .grip.w { left: -3px; }
#vt-code .grip.ne, #vt-code .grip.nw, #vt-code .grip.se, #vt-code .grip.sw { width: 12px; height: 12px; }
#vt-code .grip.ne { top: -4px; right: -4px; cursor: nesw-resize; } #vt-code .grip.sw { bottom: -4px; left: -4px; cursor: nesw-resize; }
#vt-code .grip.nw { top: -4px; left: -4px; cursor: nwse-resize; } #vt-code .grip.se { bottom: -4px; right: -4px; cursor: nwse-resize; }
#vt-code button:focus-visible { outline: 2px solid #9a8df7; outline-offset: 2px; }
#vt-code .body { flex: 1; min-height: 0; position: relative; }
#vt-code .loading { position: absolute; inset: 0; display: flex; flex-direction: column; align-items: center;
  justify-content: center; gap: 14px; background: var(--verteron-bg, #0b0d12); color: #9aa6bd;
  font: 12px var(--font-mono, monospace); }
#vt-code .loading .spinner { width: 28px; height: 28px; border-radius: 50%; border: 3px solid #273046;
  border-top-color: #f59e0b; animation: vt-code-spin .9s linear infinite; }
#vt-code .loading.failed { color: #ef4444; }
#vt-code .loading.failed .spinner { display: none; }
@keyframes vt-code-spin { to { transform: rotate(360deg); } }
@media (prefers-reduced-motion: reduce) { #vt-code .loading .spinner { animation-duration: 3s; } }
`;

export class CodeEditor {
    private root: HTMLDivElement | null = null;
    private editor: MonacoApi.editor.IStandaloneCodeEditor | null = null;
    private path: string | null = null;
    private savedVersion = 0;
    private request = 0; // the latest open/close; an open that waited for Monaco gives up if it is stale
    private rect: Rect | null = null; // the window's place, kept between openings
    private full = false;
    private usesFullscreenApi = false; // full screen through the Fullscreen API (else the browser window is filled)

    constructor(
        private readonly copy: WorkingCopy,
        private readonly staticBase: string,
        private readonly onSaved: (path: string) => void,
    ) {}

    async open(path: string): Promise<void> {
        if (this.path && this.path !== path && this.modified() && !window.confirm(`Discard the changes to ${this.path}?`)) return;
        // Monaco is loaded on first use (a few MB): the window shows a loading screen until it is ready.
        const request = ++this.request;
        this.ensureFrame();
        const title = this.root!.querySelector(".path");
        if (title && !this.editor) title.textContent = path;
        this.root!.style.display = "flex";
        let monaco: Monaco;
        try {
            monaco = await loadMonaco(this.staticBase);
        } catch (error) {
            loading = null; // the next open tries again
            if (request === this.request) this.showLoading(`The code editor could not be loaded (${(error as Error).message}). Close and try again.`, true);
            return;
        }
        if (request !== this.request) return; // closed, or another file opened, while Monaco was loading
        this.ensureEditor(monaco);
        this.hideLoading();
        const text = new TextDecoder().decode(this.copy.read(path));
        const model = monaco.editor.createModel(text, languageOf(path));
        this.editor!.getModel()?.dispose();
        this.editor!.setModel(model);
        this.path = path;
        this.savedVersion = model.getAlternativeVersionId();
        this.updateTitle();
        this.root!.style.display = "flex";
        this.editor!.focus();
    }

    private modified(): boolean {
        const model = this.editor?.getModel();
        return !!model && model.getAlternativeVersionId() !== this.savedVersion;
    }

    private ensureFrame(): void {
        if (this.root) return;
        const style = document.createElement("style");
        style.textContent = STYLE;
        document.head.appendChild(style);
        this.root = document.createElement("div");
        this.root.id = "vt-code";
        this.root.setAttribute("role", "dialog");
        this.root.setAttribute("aria-label", "Code editor");
        this.root.innerHTML = `<header><span class="path"></span>
            <button class="primary" data-act="save" title="Save (Ctrl+S)" aria-label="Save">${svg(ICON.save)}</button>
            <button data-act="full" title="Full screen" aria-label="Full screen" aria-pressed="false">${svg(ICON.maximize)}</button>
            <button class="danger" data-act="close" title="Close (Esc)" aria-label="Close the code editor">${svg(ICON.close)}</button></header>
            <div class="body"><div class="loading" role="status" aria-live="polite"><div class="spinner"></div><span>Loading the code editor…</span></div></div>
            ${EDGES.map((edge) => `<div class="grip ${edge}" data-edge="${edge}"></div>`).join("")}`;
        document.body.appendChild(this.root);
        this.root.querySelector('[data-act="save"]')!.addEventListener("click", () => this.save());
        this.root.querySelector('[data-act="full"]')!.addEventListener("click", () => void this.toggleFull());
        this.root.querySelector('[data-act="close"]')!.addEventListener("click", () => this.close());
        const header = this.root.querySelector("header") as HTMLElement;
        header.addEventListener("pointerdown", (event) => {
            if ((event.target as Element).closest("button") || this.full) return;
            this.track(event, header, (dx, dy, start) => ({ ...start, x: start.x + dx, y: start.y + dy }));
        });
        header.addEventListener("dblclick", (event) => {
            if (!(event.target as Element).closest("button")) void this.toggleFull();
        });
        for (const grip of this.root.querySelectorAll<HTMLElement>(".grip")) {
            const edge = grip.dataset["edge"] as Edge;
            grip.addEventListener("pointerdown", (event) => this.track(event, grip, (dx, dy, start) => resized(start, edge, dx, dy)));
        }
        // Leaving full screen with Esc or the browser's own controls.
        document.addEventListener("fullscreenchange", () => {
            if (this.full && document.fullscreenElement !== this.root && this.usesFullscreenApi) this.setFull(false);
        });
        window.addEventListener("resize", () => this.place());
        this.place();
    }

    // Follows one pointer from pointerdown until it is released; `apply` maps the movement to a rectangle.
    private track(event: PointerEvent, target: HTMLElement, apply: (dx: number, dy: number, start: Rect) => Rect): void {
        if (event.button !== 0 || !this.rect) return;
        event.preventDefault();
        const start = { ...this.rect };
        const x0 = event.clientX;
        const y0 = event.clientY;
        target.setPointerCapture(event.pointerId);
        const move = (e: PointerEvent): void => {
            this.rect = apply(e.clientX - x0, e.clientY - y0, start);
            this.place();
        };
        const end = (): void => {
            target.removeEventListener("pointermove", move);
            target.removeEventListener("pointerup", end);
            target.removeEventListener("pointercancel", end);
        };
        target.addEventListener("pointermove", move);
        target.addEventListener("pointerup", end);
        target.addEventListener("pointercancel", end);
    }

    // Applies the rectangle, kept inside the browser window (the title bar always stays reachable).
    private place(): void {
        if (!this.root) return;
        const vw = window.innerWidth;
        const vh = window.innerHeight;
        const r = this.rect ?? { x: vw * 0.1, y: vh * 0.08, w: vw * 0.8, h: vh * 0.84 };
        const w = Math.max(MIN_WIDTH, Math.min(r.w, vw));
        const h = Math.max(MIN_HEIGHT, Math.min(r.h, vh));
        const x = Math.min(Math.max(r.x, 0), Math.max(0, vw - w));
        const y = Math.min(Math.max(r.y, 0), Math.max(0, vh - HEADER));
        this.rect = { x, y, w, h };
        Object.assign(this.root.style, { left: `${x}px`, top: `${y}px`, width: `${w}px`, height: `${h}px` });
    }

    private async toggleFull(): Promise<void> {
        if (!this.root) return;
        if (this.full) {
            if (this.usesFullscreenApi && document.fullscreenElement === this.root) await document.exitFullscreen().catch(() => undefined);
            this.setFull(false);
            return;
        }
        this.usesFullscreenApi = false;
        if (document.fullscreenEnabled) {
            try {
                await this.root.requestFullscreen();
                this.usesFullscreenApi = true;
            } catch {
                // refused (no user gesture, policy): fill the browser window instead
            }
        }
        this.setFull(true);
    }

    private setFull(on: boolean): void {
        this.full = on;
        this.root?.classList.toggle("full", on);
        const button = this.root?.querySelector('[data-act="full"]');
        if (button) {
            button.setAttribute("aria-pressed", String(on));
            button.setAttribute("title", on ? "Exit full screen" : "Full screen");
            button.setAttribute("aria-label", on ? "Exit full screen" : "Full screen");
            button.innerHTML = svg(on ? ICON.minimize : ICON.maximize);
        }
        this.editor?.focus();
    }

    private showLoading(message: string, failed: boolean): void {
        const loader = this.root?.querySelector(".loading") as HTMLElement | null;
        if (!loader) return;
        loader.style.display = "flex";
        loader.classList.toggle("failed", failed);
        loader.querySelector("span")!.textContent = message;
    }

    private hideLoading(): void {
        const loader = this.root?.querySelector(".loading") as HTMLElement | null;
        if (loader) loader.style.display = "none";
    }

    private ensureEditor(monaco: Monaco): void {
        if (this.editor) return;
        this.editor = monaco.editor.create(this.root!.querySelector(".body") as HTMLElement, {
            theme: "verteron",
            automaticLayout: true,
            minimap: { enabled: false },
            fontFamily: '"JetBrains Mono", ui-monospace, monospace',
            fontSize: 13,
            tabSize: 4,
            scrollBeyondLastLine: false,
        });
        this.editor.addCommand(monaco.KeyMod.CtrlCmd | monaco.KeyCode.KeyS, () => this.save());
        this.editor.addCommand(monaco.KeyCode.Escape, () => this.close());
        this.editor.onDidChangeModelContent(() => this.updateTitle());
    }

    private updateTitle(): void {
        const title = this.root?.querySelector(".path");
        if (title && this.path) title.innerHTML = `${escapeHtml(this.path)}${this.modified() ? ' <span class="dirty">●</span>' : ""}`;
    }

    private save(): void {
        const model = this.editor?.getModel();
        if (!model || !this.path) return;
        this.copy.write(this.path, new TextEncoder().encode(model.getValue()));
        this.savedVersion = model.getAlternativeVersionId();
        this.updateTitle();
        this.onSaved(this.path);
    }

    private close(): void {
        if (this.modified() && !window.confirm(`Discard the changes to ${this.path}?`)) return;
        ++this.request;
        if (this.full) void this.toggleFull();
        if (this.root) this.root.style.display = "none";
        if (!this.editor) this.showLoading("Loading the code editor…", false); // closed while loading or after a failure
        this.editor?.getModel()?.dispose();
        this.path = null;
        (document.getElementById("canvas") as HTMLCanvasElement | null)?.focus();
    }
}

// The rectangle after dragging `edge` by (dx, dy); the opposite edge stays put at the minimum size.
function resized(start: Rect, edge: Edge, dx: number, dy: number): Rect {
    let { x, y, w, h } = start;
    if (edge.includes("e")) w = Math.max(MIN_WIDTH, start.w + dx);
    if (edge.includes("s")) h = Math.max(MIN_HEIGHT, start.h + dy);
    if (edge.includes("w")) {
        w = Math.max(MIN_WIDTH, start.w - dx);
        x = start.x + start.w - w;
    }
    if (edge.includes("n")) {
        h = Math.max(MIN_HEIGHT, start.h - dy);
        y = start.y + start.h - h;
    }
    return { x, y, w, h };
}

function escapeHtml(text: string): string {
    return text.replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]!);
}
