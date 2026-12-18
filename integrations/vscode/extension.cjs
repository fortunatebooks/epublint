"use strict";
const vscode = require("vscode");
const path = require("node:path");
const { Worker } = require("node:worker_threads");

function display(s) {
    return String(s).replace(/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u2028-\u202e\u2066-\u2069]/g, " ");
}

function format(issue) {
    const pos = issue.locations[0];
    const location = pos ? [display(pos.path), pos.line, pos.column].filter(Boolean).join(":") : "";
    const line = [issue.severity, issue.ID, location, display(issue.message)].filter(Boolean).join("  ");
    return [line, issue.suggestion && "  Possible match: " + display(issue.suggestion),
        issue.help && "  " + display(issue.help)].filter(Boolean).join("\n");
}

function activate(context) {
    const output = vscode.window.createOutputChannel("EPUBLint");
    let busy = false, cancelActive = null, disposed = false;
    context.subscriptions.push({ dispose() {
        disposed = true;
        cancelActive?.();
    } });

    function check(file, accessibility, token) {
        if (disposed || token.isCancellationRequested) return null;
        return new Promise((resolve, reject) => {
            const worker = new Worker(path.join(__dirname, "check.cjs"), {
                workerData: { file, accessibility },
            });
            let response, failure, cancelled = false;
            cancelActive = () => {
                if (cancelled) return;
                cancelled = true;
                void worker.terminate().catch(() => {});
            };
            const cancel = token.onCancellationRequested(cancelActive);
            worker.once("message", message => { response = message; });
            worker.once("error", error => { failure = error; });
            // Wait for the worker to release its Wasm heap before unlocking
            // the next check, even on cancellation or extension disposal.
            worker.once("exit", code => {
                cancel.dispose();
                cancelActive = null;
                if (cancelled) resolve(null);
                else if (failure || code || !response)
                    reject(failure || new Error("The validator stopped before returning a report."));
                else resolve(response);
            });
        });
    }

    async function run(uri, accessibility) {
        if (busy) return vscode.window.showInformationMessage("EPUBLint is already checking a book.");
        if (!uri) {
            const files = await vscode.window.showOpenDialog({
                canSelectMany: false, openLabel: "Check EPUB", filters: { EPUB: ["epub"] },
            });
            uri = files?.[0];
        }
        if (!uri || busy || disposed) return;
        // A file URI may still name a remote share. Reject both URI hosts
        // and UNC paths before constructing the worker or reading any file.
        if (uri.scheme !== "file" || uri.authority || /^[\\/]{2}/.test(uri.fsPath) ||
            path.extname(uri.fsPath).toLowerCase() !== ".epub")
            return vscode.window.showErrorMessage("Choose one local EPUB file.");
        busy = true;
        try {
            output.clear();
            const result = await vscode.window.withProgress({
                title: "EPUBLint is checking your book", location: vscode.ProgressLocation.Notification,
                cancellable: true,
            }, (_, token) => check(uri.fsPath, accessibility, token));
            if (!result || disposed) return;
            if (result.error) return vscode.window.showErrorMessage(result.error);
            const { report: { checker, messages, validation }, status } = result;
            const headline = status === 2 ? "Could not check this EPUB" : !validation.complete ? "Check incomplete" :
                status === 1 ? (accessibility && checker.nError === checker.nAccessibilityError ?
                    "Accessibility errors" : "Invalid EPUB") : checker.nWarning ? "Valid with warnings" : "Valid EPUB";
            const summary = headline + " · " + (checker.nError + checker.nFatal) + " errors · " +
                checker.nWarning + " warnings" + (accessibility ? " · " + checker.nReview + " for review" : "");
            output.appendLine(display(path.basename(uri.fsPath)) + "\n" + summary);
            if (checker.messagesTruncated) output.appendLine("Showing a sample of the findings.");
            if (messages.length) output.appendLine("\n" + messages.map(format).join("\n\n"));
            output.show(true);
            if (status) void vscode.window.showErrorMessage(summary);
            else if (!validation.complete || checker.nWarning) void vscode.window.showWarningMessage(summary);
            else void vscode.window.showInformationMessage(summary);
        } catch {
            void vscode.window.showErrorMessage("EPUBLint stopped. Try the native validator.");
        } finally {
            busy = false;
        }
    }
    context.subscriptions.push(output,
        vscode.commands.registerCommand("epublint.validate", uri => run(uri, false)),
        vscode.commands.registerCommand("epublint.accessibility", uri => run(uri, true)));
}

module.exports = { activate };
