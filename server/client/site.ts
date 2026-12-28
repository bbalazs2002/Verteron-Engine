// Behaviour of the server-rendered pages (no inline scripts: the pages run under a strict CSP).

document.addEventListener("submit", (event) => {
    const form = event.target as HTMLFormElement | null;
    const question = form?.dataset["confirm"];
    if (question && !window.confirm(question)) event.preventDefault();
});
