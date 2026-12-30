// Browser API checks: only the APIs the editor really uses, each with where it is used.
//   crossOriginIsolated, SharedArrayBuffer, Worker  -> threads (web/editor-shell.html refuses to start
//                                                       without isolation; -pthread workers)
//   crypto.subtle (secure context)                   -> content hashes of saved files (server/client/editor/workingCopy.ts)
//   localStorage                                     -> editor settings (engine/platform/WebPlatform.cpp)
//   navigator.clipboard.writeText                    -> copy in the editor (engine/platform/WebPlatform.cpp)
//   Fullscreen API                                   -> the full screen button (engine/platform/WebPlatform.cpp)
//   showDirectoryPicker, IndexedDB, FileSystemObserver -> File > Open local folder (server/client/editor/workspace.ts)

import type { Check, CheckResult } from "./types.js";

const CHROMIUM = "Chrome or Edge (version 113 or newer)";

export function apiChecks(): Check[] {
    return [
        {
            id: "isolation",
            group: "browser",
            title: "Cross-origin isolation",
            requirement: "required",
            enables: "threads (the editor does not start without it)",
            async run(): Promise<CheckResult> {
                if (window.crossOriginIsolated) return { status: "ok", summary: "The page is cross-origin isolated." };
                return {
                    status: "missing",
                    summary: "The page is not cross-origin isolated.",
                    help: window.isSecureContext
                        ? "The server must send Cross-Origin-Opener-Policy: same-origin and Cross-Origin-Embedder-Policy: require-corp (this server does; a proxy in between may drop them). An extension can also interfere: try a private window."
                        : "Open the site over HTTPS: browsers isolate only secure pages.",
                };
            },
        },
        {
            id: "shared-array-buffer",
            group: "browser",
            title: "SharedArrayBuffer",
            requirement: "required",
            enables: "memory shared between the engine's threads",
            async run(): Promise<CheckResult> {
                if (typeof SharedArrayBuffer === "function") return { status: "ok", summary: "Available." };
                return { status: "missing", summary: "Not available on this page.", help: "Browsers offer it only on cross-origin isolated HTTPS pages; see the isolation row." };
            },
        },
        {
            id: "workers",
            group: "browser",
            title: "Web Workers",
            requirement: "required",
            enables: "the engine's thread pool and the code editor",
            async run(): Promise<CheckResult> {
                const threads = navigator.hardwareConcurrency || 0;
                const facts = [{ label: "Logical processors", value: threads ? String(threads) : "unknown" }];
                if (typeof Worker !== "function") return { status: "missing", summary: "Web Workers are not available.", facts, help: `Use ${CHROMIUM}.` };
                return { status: "ok", summary: "Available (the thread pool has one worker per logical processor).", facts };
            },
        },
        {
            id: "web-crypto",
            group: "browser",
            title: "Web Crypto (SHA-256)",
            requirement: "required",
            enables: "saving projects (files are identified by their SHA-256 hash)",
            async run(): Promise<CheckResult> {
                if (!window.isSecureContext || !globalThis.crypto?.subtle) {
                    return { status: "missing", summary: "crypto.subtle is not available.", help: "Open the site over HTTPS: browsers offer Web Crypto only on secure pages." };
                }
                try {
                    await crypto.subtle.digest("SHA-256", new Uint8Array([1, 2, 3]));
                } catch (error) {
                    return { status: "missing", summary: `SHA-256 failed: ${error instanceof Error ? error.message : String(error)}`, help: "Update the browser." };
                }
                return { status: "ok", summary: "SHA-256 hashing works." };
            },
        },
        {
            id: "local-storage",
            group: "browser",
            title: "Local storage",
            requirement: "optional",
            enables: "remembering editor settings (such as the interface scale) between visits",
            async run(): Promise<CheckResult> {
                const key = "verteron-browser-check";
                try {
                    window.localStorage.setItem(key, "1");
                    window.localStorage.removeItem(key);
                } catch {
                    return { status: "missing", summary: "localStorage is blocked: settings are not kept.", help: "Allow site data (cookies and site storage) for this site in the browser settings." };
                }
                return { status: "ok", summary: "Available." };
            },
        },
        {
            id: "clipboard",
            group: "browser",
            title: "Clipboard (write)",
            requirement: "optional",
            enables: "copying text out of the editor",
            async run(): Promise<CheckResult> {
                if (navigator.clipboard && typeof navigator.clipboard.writeText === "function") return { status: "ok", summary: "navigator.clipboard.writeText is available." };
                return { status: "missing", summary: "The asynchronous Clipboard API is not available: copying from the editor does not work.", help: "Use HTTPS and a current browser." };
            },
        },
        {
            id: "fullscreen",
            group: "browser",
            title: "Fullscreen API",
            requirement: "optional",
            enables: "the full screen button of the editor (Shift+F11)",
            async run(): Promise<CheckResult> {
                if (document.fullscreenEnabled && typeof document.documentElement.requestFullscreen === "function") return { status: "ok", summary: "Available." };
                return { status: "missing", summary: "Full screen is not available (or disabled for this page).", help: "Use the browser's own full screen mode (F11) instead." };
            },
        },
        {
            id: "local-folder",
            group: "browser",
            title: "File System Access (local folder)",
            requirement: "optional",
            enables: "File > Open local folder: editing project files in a native IDE",
            async run(): Promise<CheckResult> {
                const w = window as Window & { showDirectoryPicker?: unknown; FileSystemObserver?: unknown };
                if (typeof w.showDirectoryPicker !== "function") {
                    return { status: "missing", summary: "showDirectoryPicker is not available: the project cannot be mirrored to a local folder.", help: `Use ${CHROMIUM} on a desktop computer.` };
                }
                const facts = [
                    { label: "FileSystemObserver", value: typeof w.FileSystemObserver === "function" ? "yes (changes are seen at once)" : "no (the folder is polled every 2 s)" },
                    { label: "IndexedDB", value: typeof indexedDB === "object" && indexedDB ? "yes (the folder is remembered)" : "no (pick the folder after each reload)" },
                ];
                return { status: "ok", summary: "The project can be mirrored to a local folder.", facts };
            },
        },
    ];
}
