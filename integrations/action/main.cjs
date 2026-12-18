"use strict";
const crypto = require("node:crypto");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { execFileSync } = require("node:child_process");
const readBook = require("../read.cjs");

// Only a fixed, controlled message may reach a workflow command. OS and
// archive errors can contain private paths, markup or control characters.
class ActionError extends Error {}

function bookPath(root, name) {
    if (!name || path.isAbsolute(name) || !name.toLowerCase().endsWith(".epub"))
        throw new ActionError("Use a workspace-relative .epub path.");
    const base = fs.realpathSync(root);
    const file = fs.realpathSync(path.resolve(base, name));
    const relative = path.relative(base, file);
    if (!relative || relative === ".." || relative.startsWith(".." + path.sep) || path.isAbsolute(relative))
        throw new ActionError("The file must be inside the workspace.");
    return file;
}

async function download(pin) {
    if (!/^\d+\.\d+\.\d+$/.test(pin.version) || !/^[0-9a-f]{64}$/.test(pin.sha256))
        throw new ActionError("Missing release pin.");
    const url = "https://github.com/fortunatebooks/epublint/releases/download/v" +
        pin.version + "/epublint-node.tgz";
    const response = await fetch(url, { signal: AbortSignal.timeout(60000) })
        .catch(() => { throw new ActionError("Could not download the pinned GitHub release."); });
    if (!response.ok) throw new ActionError("Package unavailable.");
    const archive = Buffer.from(await response.arrayBuffer());
    if (crypto.createHash("sha256").update(archive).digest("hex") !== pin.sha256)
        throw new ActionError("Checksum mismatch.");
    return archive;
}

async function check(env, pin) {
    let file;
    try {
        file = bookPath(env.GITHUB_WORKSPACE, env.INPUT_FILE);
    } catch (error) {
        if (error instanceof ActionError) throw error;
        throw new ActionError("Could not find the EPUB in the checked-out workspace.");
    }
    const accessibility = env.INPUT_ACCESSIBILITY || "false";
    if (!["true", "false"].includes(accessibility)) throw new ActionError("Use true or false.");
    const archive = await download(pin);
    const dir = fs.mkdtempSync(path.join(env.RUNNER_TEMP || os.tmpdir(), "epublint-"));
    try {
        fs.writeFileSync(path.join(dir, "tool.tgz"), archive);
        execFileSync("tar", ["-xzf", "tool.tgz", "package/index.cjs", "package/engine.cjs"],
            { cwd: dir, stdio: "ignore" });
        const { validate, MAX_BYTES } = require(path.join(dir, "package/index.cjs"));
        const result = await validate(readBook(file, MAX_BYTES), { accessibility: accessibility === "true" });
        const c = result.report.checker;
        if (c.checkerVersion !== "EPUBLint " + pin.version) throw new ActionError("Version mismatch.");
        return { status: result.status, errors: c.nFatal + c.nError, warnings: c.nWarning,
            reviews: c.nReview || 0, complete: result.complete };
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
}

async function run(env, pin) {
    let result;
    try {
        result = await check(env, pin);
    } catch (error) {
        const message = error instanceof ActionError ? error.message :
            "Could not check the file. Check file permissions, the 256 MiB limit and tar availability.";
        console.error("::error::EPUBLint. " + message);
        result = { status: 2, complete: false };
    }
    // Never write a manuscript string, filename or exception into workflow commands.
    for (const [key, value] of Object.entries(result))
        fs.appendFileSync(env.GITHUB_OUTPUT, key + "=" + value + "\n");
    if (result.errors !== undefined) {
        if (!result.complete) console.log("::warning::EPUBLint could not finish every selected check.");
        const level = result.status ? "::error::" : "";
        console.log(level + "EPUBLint found " + result.errors + " errors, " + result.warnings +
            " warnings and " + result.reviews + " questions for review.");
    }
    return result.status;
}

if (require.main === module) {
    run(process.env, require("./release.json")).then(status => { process.exitCode = status; })
        .catch(() => { console.error("::error::EPUBLint could not write outputs."); process.exitCode = 2; });
}
module.exports = { check, run };
