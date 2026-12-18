"use strict";
const id = name => document.getElementById(name);
const filters = [...document.querySelectorAll("[data-filter]")];
const help = {
    "RSC-012": "Check the text after # in the link. It must match an id in the target document, including capitalization.",
    "RSC-007": "Compare the link with the file path in the EPUB. Check spelling, capitalization and relative folders.",
    "RSC-001": "Check the path in the package manifest and make sure your export includes the file.",
    "PKG-004": "Try exporting a fresh copy. The archive may be incomplete or damaged.",
    "PKG-006": "Repackage the EPUB with the mimetype file first, stored without compression.",
};
let worker = null;
let report = null;
let severity = "all";

function stop() {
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

function text(tag, value, style) {
    const element = document.createElement(tag);
    element.textContent = value;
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
        if (!item.hidden) visible++;
    }
    id("no-matches").hidden = visible !== 0;
    id("live").textContent = visible + (visible === 1 ? " finding shown" : " findings shown");
}

function finding(item) {
    const row = document.createElement("li");
    const warning = item.severity === "WARNING";
    const label = warning ? "Warning" : item.severity === "FATAL" ? "Fatal error" : "Error";
    row.dataset.type = warning ? "warnings" : "errors";
    row.append(text("span", label, warning ? "badge warning" : "badge"), text("code", item.ID),
               text("h3", item.message));
    for (const location of item.locations) {
        let path = location.path;
        if (location.line) path += " · line " + location.line;
        if (location.column) path += ", column " + location.column;
        row.append(text("p", path, "location"));
    }
    if (help[item.ID]) row.append(text("p", help[item.ID], "tip"));
    return row;
}

function present(file, result) {
    report = result;
    const { nFatal, nError, nWarning, messagesTruncated } = report.checker;
    const errors = nFatal + nError;
    id("filename").textContent = file.name;
    id("errors").textContent = errors;
    id("warnings").textContent = nWarning;
    id("errors-label").textContent = errors === 1 ? "Error" : "Errors";
    id("warnings-label").textContent = nWarning === 1 ? "Warning" : "Warnings";
    id("summary").className = "summary" + (errors ? " error" : nWarning ? " warn" : "");
    id("outcome").textContent = nFatal ? "Check incomplete" : errors ? "Needs attention" :
        nWarning ? "Review warnings" : "No issues found";
    id("details").textContent = nFatal ? "A fatal error stopped the check. Fix it and try again." :
        errors === 1 ? "Fix the error below, then check a new export." :
        errors ? "Fix the errors below, then check a new export." :
        nWarning ? "No errors found. Review the warnings below." : "Your file passed all implemented checks.";
    id("findings").hidden = !report.messages.length;
    id("truncated").hidden = !messagesTruncated;
    id("search").value = "";
    id("issues").replaceChildren(...report.messages.map(finding));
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
    id("working").textContent = file.name;
    show("busy");
    const fail = () => reset("Could not run the check. Try a current browser with WebAssembly enabled or use the native version.");
    const url = URL.createObjectURL(new Blob([id("engine").textContent], { type: "text/javascript" }));
    try {
        const current = worker = new Worker(url);
        current.onmessage = ({ data }) => {
            if (worker !== current) return;
            stop();
            if (!data) return fail();
            present(file, data);
        };
        current.onerror = current.onmessageerror = () => { if (worker === current) fail(); };
        current.postMessage(file);
    } catch {
        fail();
    } finally {
        URL.revokeObjectURL(url);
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
id("search").oninput = () => filter(severity);
id("save").onclick = () => {
    if (!report) return;
    const url = URL.createObjectURL(new Blob([JSON.stringify(report, null, 2)], { type: "application/json" }));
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
