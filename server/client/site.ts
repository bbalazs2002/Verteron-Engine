// Behaviour of the server-rendered pages (no inline scripts: the pages run under a strict CSP).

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
