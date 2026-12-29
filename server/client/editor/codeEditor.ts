// The built-in code editor: a Monaco window over the canvas for one project file at a time. Ctrl+S (or
// Save) writes the working copy; the editor then mirrors it to the local folder and the engine reloads
// what depends on it.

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

const STYLE = `
#vt-code { position: fixed; inset: 8% 10%; z-index: 30; display: flex; flex-direction: column;
  border: 1px solid var(--verteron-border, #273046); border-top: 2px solid var(--verteron-beam, #f59e0b);
  border-radius: 8px; background: var(--verteron-surface, #121620); box-shadow: 0 24px 60px rgba(0,0,0,.55); }
#vt-code header { display: flex; align-items: center; gap: 10px; height: 36px; padding: 0 10px 0 14px;
  border-bottom: 1px solid var(--verteron-border, #273046); font: 12px var(--font-mono, monospace); color: #9aa6bd; }
#vt-code header .path { flex: 1; color: #f1f5f9; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
#vt-code header .dirty { color: #fbbf24; }
#vt-code button { font: 12px var(--font-sans, sans-serif); padding: 3px 10px; border-radius: 6px; cursor: pointer;
  border: 1px solid #273046; background: #1a2030; color: #f1f5f9; }
#vt-code button.primary { background: #f59e0b; border-color: #f59e0b; color: #0b0d12; font-weight: 600; }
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
        this.root.innerHTML = `<header><span class="path"></span><button class="primary" data-act="save">Save</button>
            <button data-act="close" aria-label="Close the code editor">Close</button></header><div class="body">
            <div class="loading" role="status" aria-live="polite"><div class="spinner"></div><span>Loading the code editor…</span></div></div>`;
        document.body.appendChild(this.root);
        this.root.querySelector('[data-act="save"]')!.addEventListener("click", () => this.save());
        this.root.querySelector('[data-act="close"]')!.addEventListener("click", () => this.close());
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
        if (this.root) this.root.style.display = "none";
        if (!this.editor) this.showLoading("Loading the code editor…", false); // closed while loading or after a failure
        this.editor?.getModel()?.dispose();
        this.path = null;
        (document.getElementById("canvas") as HTMLCanvasElement | null)?.focus();
    }
}

function escapeHtml(text: string): string {
    return text.replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]!);
}
