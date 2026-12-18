"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { validate, createValidator } = require(path.resolve(process.argv[2]));
const fixture = name => fs.readFileSync(path.join(process.argv[3], name + ".epub"));

async function run() {
    const archive = fixture("valid");
    const first = await validate(archive);
    assert.equal(first.status, 0);
    assert.equal(first.report.checker.checkerVersion, "EPUBLint " + process.argv[4]);
    assert.deepEqual(first.report.messages, []);
    const concurrent = await Promise.all([validate(archive), validate(fixture("invalid")), validate(archive)]);
    assert.deepEqual(concurrent.map(item => item.status), [0, 1, 0]);
    assert.deepEqual(concurrent.map(item => item.cacheHits), [0, 0, 0]);
    await assert.rejects(validate(archive, "false"), TypeError);
    assert.equal((await validate(archive)).valid, true);
    const checker = await createValidator();
    const padded = Buffer.concat([Buffer.from([0]), archive, Buffer.from([0])]);
    assert.equal(checker.validate(padded.subarray(1, -1)).valid, true);
    const hit = checker.validate(Uint8Array.from(archive).buffer);
    assert.ok(hit.cacheHits > 0);
    assert.deepEqual(hit.report, first.report);
    checker.reset();
    const next = checker.validate(archive, { dependencies: true, accessibility: true });
    assert.equal(next.cacheHits, 0);
    assert.ok(next.report.dependencies.paths.length > 0);
    assert.ok(next.report.checker.accessibility);
    const bad = checker.validate(fixture("invalid"), { excerpts: true });
    assert.equal(bad.status, 1);
    assert.ok(bad.report.messages.some(item => item.ID === "RSC-005" && item.locations[0].excerpt));
    assert.equal(checker.validate(fixture("truncated")).valid, false);
    assert.equal(checker.validate(new Uint8Array()).valid, false);
    assert.throws(() => checker.validate(archive, true), TypeError);
    assert.throws(() => checker.validate(archive, []), TypeError);
    assert.equal(checker.validate(archive, { accessibility: undefined }).valid, true);
    assert.throws(() => checker.validate(archive, { typo: true }), TypeError);
    assert.throws(() => checker.validate(archive, { excerpts: "false" }), TypeError);
    assert.throws(() => checker.validate("book.epub"), TypeError);
    checker.close();
    checker.close();
    assert.throws(() => checker.validate(archive), /closed/);
    assert.throws(() => checker.reset(), /closed/);
}

run().catch(error => { console.error(error); process.exitCode = 1; });
