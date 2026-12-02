"use strict";

const query = document.getElementById("query");
const results = document.getElementById("results");
const empty = document.getElementById("no-results");
const normalize = (text) => text.toLowerCase().replace(/ё/g, "е");
const methods = Array.from(results.children, (element) => ({
    element,
    text: normalize(element.querySelector("a").textContent + " " + element.querySelector("span").textContent)
}));

query.addEventListener("input", () => {
    const terms = normalize(query.value.trim()).split(/\s+/).filter(Boolean);
    let matches = 0;
    for (const { element, text } of methods) {
        element.hidden = !terms.every((term) => text.includes(term));
        if (!element.hidden) matches++;
    }
    results.hidden = !terms.length || !matches;
    empty.hidden = !terms.length || Boolean(matches);
});
document.getElementById("search-panel").hidden = false;

const theme = document.getElementById("theme");
function applyTheme(value) {
    if (value) document.documentElement.dataset.theme = value;
    else delete document.documentElement.dataset.theme;
}
try {
    const saved = localStorage.getItem("fbe-api-theme");
    if (saved === "light" || saved === "dark") theme.value = saved;
} catch (_) {
    // Browsers may disable storage for local files.
}
applyTheme(theme.value);
theme.addEventListener("change", () => {
    applyTheme(theme.value);
    try { localStorage.setItem("fbe-api-theme", theme.value); }
    catch (_) { /* The selected theme still applies to this page. */ }
});
document.getElementById("theme-control").hidden = false;

const languageLinks = document.querySelectorAll("#language a");
function updateLanguageLink() {
    const fragment = /^#api-[a-z0-9]+$/.test(location.hash) ? location.hash : "";
    for (const link of languageLinks) link.hash = fragment;
}
window.addEventListener("hashchange", updateLanguageLink);
updateLanguageLink();

function legacyCopy(text) {
    const control = document.createElement("textarea");
    control.value = text;
    control.readOnly = true;
    control.style.position = "fixed";
    control.style.opacity = "0";
    document.body.appendChild(control);
    const previous = document.activeElement;
    control.select();
    try { return document.execCommand("copy"); }
    catch (_) { return false; }
    finally {
        control.remove();
        if (previous) previous.focus();
    }
}

const status = document.getElementById("copy-status");
let clearStatus;
for (const button of document.querySelectorAll(".copy")) {
    button.hidden = false;
    button.addEventListener("click", async () => {
        const code = button.parentElement.querySelector("code");
        let copied = legacyCopy(code.textContent);
        if (!copied && navigator.clipboard) {
            try {
                await navigator.clipboard.writeText(code.textContent);
                copied = true;
            } catch (_) { /* Leave the sample selected for manual copying. */ }
        }
        if (!copied) {
            const range = document.createRange();
            range.selectNodeContents(code);
            const selection = window.getSelection();
            selection.removeAllRanges();
            selection.addRange(range);
        }
        status.textContent = copied ? document.body.dataset.copied : document.body.dataset.copyFailed;
        clearTimeout(clearStatus);
        clearStatus = setTimeout(() => { status.textContent = ""; }, 2500);
    });
}
