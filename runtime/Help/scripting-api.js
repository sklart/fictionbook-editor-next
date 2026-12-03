"use strict";

const query = document.getElementById("query");
const header = document.querySelector(".reference-header");
const searchResults = document.querySelector(".search-results");
const results = document.getElementById("results");
const empty = document.getElementById("no-results");
const normalize = (text) => text.toLowerCase().replace(/ё/g, "е");
const searchEntries = Array.from(results.children, (element) => ({
    element,
    text: normalize(Array.from(element.children, child => child.textContent).join(" "))
}));

function updateSearch() {
    const terms = normalize(query.value.trim()).split(/\s+/).filter(Boolean);
    let matches = 0;
    for (const { element, text } of searchEntries) {
        element.hidden = !terms.every((term) => text.includes(term));
        if (!element.hidden) matches++;
    }
    results.hidden = !terms.length || !matches;
    empty.hidden = !terms.length || Boolean(matches);
    searchResults.hidden = !terms.length;
}
query.addEventListener("input", updateSearch);
function clearSearch() {
    query.value = "";
    updateSearch();
}
results.addEventListener("click", event => {
    if (event.target.closest("a") && !event.ctrlKey && !event.metaKey && !event.shiftKey && !event.altKey) {
        clearSearch();
    }
});
document.addEventListener("keydown", event => {
    const searchShortcut = event.key.toLowerCase() === "k" || event.code === "KeyK";
    if (event.ctrlKey && !event.altKey && !event.metaKey && !event.shiftKey && searchShortcut) {
        event.preventDefault();
        document.getElementById("language").open = false;
        query.focus({ preventScroll: true });
        query.select();
    } else if (event.key === "Escape" && event.target.closest("#search-panel") && query.value) {
        event.preventDefault();
        clearSearch();
        query.focus({ preventScroll: true });
    }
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
    const fragment = /^#(?:api-[a-z0-9]+|category-[a-z]+|examples-[a-z]+|(?:batch-example|practical-api)-[a-z-]+|getting-started|method-reference|practical-examples|compatibility|alphabetical-index|fbe-286-compatibility)$/.test(location.hash)
        ? location.hash : "";
    for (const link of languageLinks) link.hash = fragment;
}
window.addEventListener("hashchange", updateLanguageLink);
updateLanguageLink();

const referenceLinks = new Map(Array.from(document.querySelectorAll("#reference-nav a"), link => [link.hash, link]));
const sectionAnchors = Array.from(document.querySelectorAll("main .anchor")).filter(anchor =>
    referenceLinks.has("#" + anchor.id));
let currentLink;
function selectReferenceLink(link, reveal) {
    if (currentLink !== link) {
        if (currentLink) currentLink.removeAttribute("aria-current");
        currentLink = link;
        if (link) link.setAttribute("aria-current", "location");
    }
    if (reveal && link) {
        const category = link.closest(".category-nav");
        if (category) category.open = true;
    }
}

function selectLocation() {
    const link = referenceLinks.get(location.hash);
    if (link) selectReferenceLink(link, true);
}
function fragmentTarget() {
    try { return document.getElementById(decodeURIComponent(location.hash.slice(1))); }
    catch (_) { return null; }
}
let headerHeight = 0;
function measureHeader() {
    headerHeight = Math.ceil(header.getBoundingClientRect().height);
    document.documentElement.style.setProperty("--reference-header-height", headerHeight + "px");
}
measureHeader();
if (typeof window.ResizeObserver === "function") {
    new window.ResizeObserver(measureHeader).observe(header);
} else {
    window.addEventListener("resize", measureHeader);
}
let scrollFrame = 0;
window.addEventListener("scroll", () => {
    if (scrollFrame) return;
    scrollFrame = window.requestAnimationFrame(() => {
        scrollFrame = 0;
        const target = fragmentTarget();
        if (target && referenceLinks.has(location.hash) &&
            Math.abs(target.getBoundingClientRect().top - headerHeight) <= 24) {
            selectLocation();
            return;
        }
        let current = sectionAnchors[0];
        for (const section of sectionAnchors) {
            if (section.getBoundingClientRect().top > headerHeight + 24) break;
            current = section;
        }
        if (current) selectReferenceLink(referenceLinks.get("#" + current.id), current.id.startsWith("api-"));
    });
}, { passive: true });
window.addEventListener("hashchange", selectLocation);
selectReferenceLink(referenceLinks.get("#getting-started"), false);
selectLocation();
// The browser may have followed the initial fragment before measuring the search bar.
if (location.hash) {
    window.requestAnimationFrame(() => {
        const target = fragmentTarget();
        if (target) target.scrollIntoView();
    });
}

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
