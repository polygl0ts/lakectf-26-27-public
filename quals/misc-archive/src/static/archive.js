const resetSubmitButtons = () => {
    document.querySelectorAll("form[aria-busy='true']").forEach((form) => {
        const button = form.querySelector("button[type='submit']");
        const label = button?.querySelector(".button-label");

        form.removeAttribute("aria-busy");
        if (!button || !label) return;

        button.disabled = false;
        button.classList.remove("is-loading");
        label.textContent = label.dataset.label;
    });
};

document.querySelectorAll("form").forEach((form) => {
    form.addEventListener("submit", () => {
        if (!form.checkValidity()) return;

        const button = form.querySelector("button[type='submit']");
        const label = button?.querySelector(".button-label");
        if (!button || !label || button.disabled) return;

        label.dataset.label = label.textContent;
        label.textContent = label.dataset.loading;
        button.disabled = true;
        button.classList.add("is-loading");
        form.setAttribute("aria-busy", "true");
    });
});

window.addEventListener("pageshow", resetSubmitButtons);
