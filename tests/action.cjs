"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { check, run } = require("../integrations/action/main.cjs");

async function test(tmp) {
    const bytes = fs.readFileSync(process.argv[2]);
    const pin = { version: process.argv[4], sha256: process.argv[5] };
    global.fetch = async url => {
        assert.equal(url, "https://github.com/fortunatebooks/epublint/releases/download/v" +
            pin.version + "/epublint-node.tgz");
        return new Response(bytes);
    };
    const work = path.join(tmp, "work");
    fs.mkdirSync(work);
    const job = { GITHUB_WORKSPACE: work, RUNNER_TEMP: tmp, INPUT_FILE: "Edition 1 & 2.epub",
        GITHUB_OUTPUT: path.join(tmp, "settings") };
    const load = kind => fs.copyFileSync(path.join(process.argv[3], kind + ".epub"), path.join(work, job.INPUT_FILE));
    load("valid");
    assert.equal(await run(job, pin), 0);
    assert.match(fs.readFileSync(job.GITHUB_OUTPUT, "utf8"), /status=0\nerrors=0\nwarnings=0\nreviews=0\ncomplete=true/);
    await assert.rejects(check(job, { ...pin, sha256: "0".repeat(64) }), /Checksum/);
    await assert.rejects(check({ ...job, INPUT_ACCESSIBILITY: "yes" }, pin), /true or false/);
    fs.writeFileSync(path.join(tmp, "private.epub"), "");
    await assert.rejects(check({ ...job, INPUT_FILE: "../private.epub" }, pin), /inside/);
    if (process.platform !== "win32") {
        fs.symlinkSync("../private.epub", path.join(work, "alias.epub"));
        await assert.rejects(check({ ...job, INPUT_FILE: "alias.epub" }, pin), /inside/);
    }
    fs.truncateSync(job.GITHUB_OUTPUT);
    load("encrypted");
    assert.equal(await run(job, pin), 0);
    assert.match(fs.readFileSync(job.GITHUB_OUTPUT, "utf8"), /^status=0\nerrors=0\nwarnings=1\nreviews=0\ncomplete=false\n$/);
    load("invalid");
    const bad = await check({ ...job, INPUT_ACCESSIBILITY: "true" }, pin);
    assert.equal(bad.complete, true);
    assert.equal(bad.status, 1);
    assert.ok(bad.errors > 0);
    load("truncated");
    assert.equal((await check(job, pin)).status, 1);
}
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), "epublint-test-"));
test(tmp).catch(error => { console.error(error); process.exitCode = 1; })
    .finally(() => fs.rmSync(tmp, { recursive: true, force: true }));
