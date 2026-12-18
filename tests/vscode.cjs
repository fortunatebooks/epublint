// Run the packaged extension and its real worker with a minimal VS Code host.
"use strict";
const assert = require("node:assert/strict");
const Module = require("node:module");
const path = require("node:path");
const folder = path.resolve(process.argv[2]);
const commands = new Map();
let lines = [], error = "", info = "", warning = "", onCancel, preCancelled = false;
const host = {
    window: {
        createOutputChannel: () => ({
            clear: () => { lines = []; },
            appendLine: line => lines.push(line),
            show() {},
        }),
        withProgress: (_, fn) => fn({}, {
            isCancellationRequested: preCancelled,
            onCancellationRequested: fn => { onCancel = fn; return { dispose() {} }; },
        }),
        showErrorMessage: s => { error = s; },
        showWarningMessage: s => { warning = s; },
        showInformationMessage(s) { info = s; },
    },
    commands: { registerCommand: (id, fn) => commands.set(id, fn) },
    ProgressLocation: { Notification: 1 },
};
const orig = Module._load;
Module._load = function(name, ...args) {
    if (name === "vscode") return host;
    return orig.call(this, name, ...args);
};
const subscriptions = [];
require(folder).activate({ subscriptions });
Module._load = orig;

async function run() {
    const check = commands.get("epublint.validate");
    const file = name => ({ scheme: "file", fsPath: path.resolve(process.argv[3], name + ".epub") });
    await check(file("valid"));
    assert.match(lines[0], /Valid EPUB/);
    await check(file("invalid"));
    assert.match(error, /Invalid EPUB/);
    assert.match(lines[1], /RSC-005/);
    await check(file("encrypted"));
    assert.match(warning, /Check incomplete/);
    assert.match(lines[1], /RSC-004/);
    await check(file("truncated"));
    assert.match(error, /incomplete/);
    await check(file("missing"));
    assert.match(error, /Could not check/);
    for (const uri of [{ scheme: "https" }, { ...file("valid"), authority: "host" },
                       { scheme: "file", fsPath: "\\\\host\\share\\book.epub" },
                       { scheme: "file", fsPath: "//host/share/book.epub" }]) {
        error = "";
        await check(uri);
        assert.match(error, /local EPUB/);
    }
    const pending = check(file("valid"));
    onCancel();
    await Promise.resolve();
    await check(file("invalid"));
    assert.match(info, /already checking/);
    await pending;
    assert.deepEqual(lines, []);
    await commands.get("epublint.accessibility")(file("valid"));
    assert.match(lines[0], /for review/);
    preCancelled = true;
    await check(file("invalid"));
    assert.deepEqual(lines, []);
    preCancelled = false;
    const last = check(file("valid"));
    subscriptions[0].dispose();
    await last;
    assert.deepEqual(lines, []);
}

run().catch(error => { console.error(error); process.exitCode = 1; });
