// Behaviour of the server-rendered pages (no inline scripts: the pages run under a strict CSP).

import { Api } from "./editor/api.js";
import { importProject } from "./projectImport.js";
import { startSpace } from "./space/main.js";

startSpace();

document.addEventListener("submit", (event) => {
    const form = event.target as HTMLFormElement | null;
    const question = form?.dataset["confirm"];
    if (question && !window.confirm(question)) event.preventDefault();
});

// Dialogs (the engine version of a project): a button names the dialog to open as a modal. The server
// renders a dialog `open` with its answer (a question or an error) after a form post; it is reopened as
// a modal so the page behind it is inert.
document.addEventListener("click", (event) => {
    const button = (event.target as Element | null)?.closest<HTMLElement>("[data-open-dialog]");
    if (!button) return;
    const dialog = document.getElementById(button.dataset["openDialog"] ?? "");
    if (!(dialog instanceof HTMLDialogElement)) return;
    button.closest("details")?.removeAttribute("open");
    dialog.showModal();
});

for (const dialog of document.querySelectorAll<HTMLDialogElement>("dialog[data-modal-open]")) {
    dialog.close();
    dialog.showModal();
}

// Import project (the Projects page): pick an exported project zip; it becomes a new project and opens.
const importButton = document.getElementById("import-project") as HTMLButtonElement | null;
const importFile = document.getElementById("import-project-file") as HTMLInputElement | null;
const importStatus = document.getElementById("import-project-status");
if (importButton && importFile && importStatus) {
    importButton.addEventListener("click", () => importFile.click());
    importFile.addEventListener("change", () => {
        const file = importFile.files?.[0];
        importFile.value = "";
        if (!file) return;
        const api = new Api(importButton.dataset["api"] ?? "/api", importButton.dataset["csrf"] ?? "");
        const show = (text: string, error = false) => {
            importStatus.textContent = text;
            importStatus.classList.toggle("err", error);
        };
        importButton.disabled = true;
        importProject(api, file, (text) => show(text))
            .then((id) => {
                show("Imported. Opening the editor…");
                window.location.href = `${importButton.dataset["editor"] ?? "/editor/"}${id}`;
            })
            .catch((error: unknown) => {
                show(`Import failed: ${(error as Error).message ?? String(error)}`, true);
                importButton.disabled = false;
            });
    });
}
