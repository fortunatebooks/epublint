// A build check for the portable module with no browser or npm dependencies.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const create = require(path.resolve(process.argv[2]));

async function run() {
    const engine = await create();
    for (const kind of ["valid", "invalid", "encrypted", "truncated", "valid"]) {
        const bytes = fs.readFileSync(path.join(process.argv[3], kind + ".epub"));
        const data = engine._malloc(bytes.length);
        assert.ok(data);
        engine.HEAPU8.set(bytes, data);
        const report = engine._epublint_validate_bytes(0, data, bytes.length);
        engine._free(data);
        assert.ok(report);
        const { checker, messages, validation } = JSON.parse(engine.UTF8ToString(engine._epublint_json(report)));
        const status = engine._epublint_status(report);
        engine._epublint_report_free(report);
        assert.equal(status, kind === "valid" || kind === "encrypted" ? 0 : 1);
        assert.equal(validation.status, status);
        assert.equal(validation.complete, kind !== "truncated" && kind !== "encrypted");
        if (kind === "valid") assert.deepEqual(messages, []);
        if (kind === "invalid") assert.ok(messages.some(item => item.ID === "RSC-005"));
        if (kind === "truncated") assert.ok(checker.nFatal);
    }
}

run().catch(error => { console.error(error); process.exitCode = 1; });
