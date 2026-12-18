"use strict";
const id = name => document.getElementById(name);
const filters = [...document.querySelectorAll("[data-filter]")];
const advice = new Map();
for (const [codes, tips] of @TIPS@) {
    for (const code of codes.split(" ")) advice.set(code, tips);
}
const language = id("language");
const preferred = navigator.language.split(/[-_]/)[0].toLowerCase();
if (["de", "es", "fr"].includes(preferred)) language.value = preferred;
let worker = null;
let workerUrl = null;
let reader = null;
let report = null;
let severity = "all";

function stop() {
    if (reader) {
        const pending = reader;
        reader = null;
        pending.abort();
    }
    if (workerUrl) URL.revokeObjectURL(workerUrl);
    workerUrl = null;
    worker?.terminate();
    worker = null;
}

function show(name) {
    for (const view of ["start", "busy", "results"]) id(view).hidden = view !== name;
    id(name).querySelector("h1").focus({ preventScroll: true });
    window.scrollTo(0, 0);
}

function reset(message = "") {
    stop();
    report = null;
    id("issues").replaceChildren();
    id("working").textContent = id("filename").textContent = id("live").textContent = "";
    id("search").value = "";
    id("notice").textContent = message;
    id("notice").hidden = !message;
    show("start");
}

function display(value) {
    return String(value).replace(/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u2028-\u202e\u2066-\u2069]/g,
        ch => "\\u" + ch.charCodeAt(0).toString(16).padStart(4, "0").toUpperCase());
}

function text(tag, value, style) {
    const element = document.createElement(tag);
    element.textContent = display(value);
    if (style) element.className = style;
    return element;
}

function filter(value) {
    severity = value;
    for (const button of filters) button.setAttribute("aria-pressed", button.dataset.filter === value);
    const query = id("search").value.toLowerCase().trim();
    let visible = 0;
    for (const item of id("issues").children) {
        const skip = value !== "all" && item.dataset.type !== value;
        item.hidden = skip || !item.textContent.toLowerCase().includes(query);
        if (!item.hidden) {
            visible += Number(item.dataset.count);
            const locations = item.querySelector("details");
            if (locations && query) locations.open = true;
        }
    }
    id("no-matches").hidden = visible !== 0;
    id("live").textContent = visible + (visible === 1 ? " finding shown" : " findings shown");
}

function cards(messages) {
    const groups = new Map();
    for (const item of messages) {
        // Use complete targets only. The display string can be shortened, and
        // the same diagnostic ID can describe unrelated problems.
        const key = item.targetPath && (item.ID === "RSC-007" || item.ID === "RSC-012")
            ? JSON.stringify([item.severity, item.ID, item.targetPath, item.targetId])
            : item.ID === "A11Y-005" ? item.ID : Symbol();
        if (!groups.has(key)) groups.set(key, []);
        groups.get(key).push(item);
    }
    return [...groups.values()].map(finding);
}

function finding(items) {
    const item = items[0];
    const row = document.createElement("li");
    const warning = item.severity === "WARNING";
    const review = item.severity === "REVIEW";
    const label = review ? "Review" : warning ? "Warning" : item.severity === "FATAL" ? "Fatal error" : "Error";
    row.dataset.type = review ? "review" : warning ? "warnings" : "errors";
    row.dataset.count = items.length;
    row.append(text("span", label, review ? "badge review" : warning ? "badge warning" : "badge"), text("code", item.ID),
               text("h3", item.message));
    if (item.suggestion && items.every(other => other.suggestion === item.suggestion)) {
        const tip = text("p", item.targetId ? "Possible ID  " : "Possible archive path  ", "suggestion");
        tip.append(text("code", item.suggestion));
        row.append(tip);
    }
    const locations = items.flatMap(issue => issue.locations);
    let list = row;
    if (locations.length > 1) {
        list = document.createElement("details");
        list.append(text("summary", locations.length + " locations"));
        row.append(list);
    }
    for (const location of locations) {
        let path = location.path;
        if (location.line) path += " · line " + location.line;
        if (location.column) path += ", column " + location.column;
        list.append(text("p", path, "location"));
        if (location.excerpt) list.append(text("pre", location.excerpt.replaceAll("\t", "    "), "excerpt"));
    }
    const translated = advice.get(item.ID)?.[language.value];
    if (translated || item.help) {
        const tip = text("p", translated || item.help, "tip");
        if (translated) tip.lang = language.value;
        if (item.reference) {
            const link = text("a", "Read the rule ↗");
            link.lang = "en";
            link.href = item.reference;
            link.target = "_blank";
            link.rel = "noreferrer";
            tip.append(" ", link);
        }
        row.append(tip);
    }
    return row;
}

function present(file, result) {
    report = result;
    const { nFatal, nError, nWarning, nReview = 0, accessibility, messagesTruncated } = report.checker;
    const { complete } = report.validation;
    const errors = nFatal + nError;
    const { nAccessibilityError = 0, nAccessibilityWarning = 0 } = report.checker;
    const auditOnly = nAccessibilityError && nAccessibilityError === nError;
    id("filename").textContent = display(file.name);
    id("errors").textContent = errors;
    id("warnings").textContent = nWarning;
    id("errors-label").textContent = errors === 1 ? "Error" : "Errors";
    id("warnings-label").textContent = nWarning === 1 ? "Warning" : "Warnings";
    id("summary").className = "summary" + (errors ? " error" : !complete || nWarning ? " warn" : "");
    id("outcome").textContent = !complete ? "Check incomplete" : auditOnly ? "Accessibility errors" :
        errors ? "Invalid" : nWarning ? "Valid with warnings" : "Valid";
    id("details").textContent = nFatal ? "A fatal error stopped the check. Fix it and try again." :
        !complete ? "Some checks couldn’t finish. Review the findings and try again." :
        auditOnly ? "The EPUB checks found no errors. Review the accessibility findings below." :
        errors === 1 ? "Fix the error below, then check a new export." :
        errors ? "Fix the errors below, then check a new export." :
        nWarning ? "No errors found. Review the warnings below." :
        nReview ? "No errors found. Consider the questions below." : "Your book passed the EPUB rules we check.";
    id("review-filter").hidden = !accessibility;
    id("audit-note").hidden = !accessibility;
    id("audit-note").textContent = accessibility
        ? "Accessibility · " + nAccessibilityError + (nAccessibilityError === 1 ? " error, " : " errors, ") +
          nAccessibilityWarning + (nAccessibilityWarning === 1 ? " warning, " : " warnings, ") +
          nReview + (nReview === 1 ? " question" : " questions") +
          " for review. Check contrast, reading order and descriptions by hand."
        : "";
    id("findings").hidden = !report.messages.length;
    id("truncated").hidden = !messagesTruncated;
    id("search").value = "";
    id("issues").replaceChildren(...cards(report.messages));
    filter("all");
    show("results");
}

function check(files) {
    if (!files.length) return;
    if (files.length !== 1) return reset("Choose one EPUB at a time.");
    const file = files[0];
    if (!/\.epub$/i.test(file.name)) return reset("Choose a file with the .epub extension.");
    if (file.size > 256 * 1024 * 1024) return reset("This book exceeds 256 MiB. Use the native version for larger files.");
    reset();
    id("working").textContent = display(file.name);
    show("busy");
    const fail = () => reset("Could not run the check. Try a current browser with WebAssembly enabled or use the native version.");
    try {
        // WebKit can load the worker asynchronously after the constructor
        // returns. Keep its blob URL alive until completion or cancellation.
        workerUrl = URL.createObjectURL(new Blob([id("engine").textContent], { type: "text/javascript" }));
        const current = worker = new Worker(workerUrl);
        current.onmessage = ({ data }) => {
            if (worker !== current) return;
            stop();
            if (!data) return fail();
            present(file, data);
        };
        current.onerror = current.onmessageerror = () => { if (worker === current) fail(); };
        const flags = (id("excerpts").checked ? 1 : 0) | (id("accessibility").checked ? 2 : 0);
        id("excerpts").checked = false;
        // Transfer the bytes once. Passing a File to a worker under file:
        // can fail when the document and worker have opaque origins.
        const pending = reader = new FileReader();
        pending.onerror = () => { if (reader === pending) fail(); };
        pending.onload = () => {
            if (reader !== pending || worker !== current) return;
            reader = null;
            const buffer = pending.result;
            try {
                current.postMessage({ buffer, flags }, [buffer]);
            } catch {
                fail();
            }
        };
        pending.readAsArrayBuffer(file);
    } catch {
        fail();
    }
}

id("choose").onclick = () => id("file").click();
id("file").onchange = event => {
    check(event.target.files);
    event.target.value = "";
};
id("demo").onclick = () => {
    const bytes = Uint8Array.from(atob("@DEMO@"), ch => ch.charCodeAt(0));
    check([new File([bytes], "broken-link-sample.epub", { type: "application/epub+zip" })]);
};
id("help").onclick = () => id("about").showModal();
id("licenses").onclick = () => id("notices").showModal();
id("reset").onclick = id("cancel").onclick = () => reset();
for (const button of filters) button.onclick = () => filter(button.dataset.filter);
language.onchange = () => {
    if (!report) return;
    id("issues").replaceChildren(...cards(report.messages));
    filter(severity);
};
id("search").oninput = () => filter(severity);
id("save").onclick = () => {
    if (!report) return;
    const url = URL.createObjectURL(new Blob([JSON.stringify(report, (key, value) => key === "excerpt" ? undefined : value, 2)], { type: "application/json" }));
    const link = document.createElement("a");
    link.href = url;
    link.download = id("filename").textContent.replace(/\.epub$/i, "") + ".epublint.json";
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 30000);
};
document.addEventListener("dragover", event => {
    event.preventDefault();
    if (event.dataTransfer.types.includes("Files")) document.body.classList.add("dragging");
});
document.addEventListener("dragleave", event => {
    if (!event.relatedTarget) document.body.classList.remove("dragging");
});
document.addEventListener("drop", event => {
    event.preventDefault();
    document.body.classList.remove("dragging");
    if (!document.querySelector("dialog[open]")) check(event.dataTransfer.files);
});
