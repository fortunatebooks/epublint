"use strict";

const createEngine = require("./engine.cjs");
const MAX_BYTES = 256 * 1024 * 1024;

function view(input) {
    if (input instanceof ArrayBuffer) input = new Uint8Array(input);
    if (!(input instanceof Uint8Array) || !ArrayBuffer.isView(input))
        throw new TypeError("Pass a Buffer, Uint8Array or ArrayBuffer.");
    const bytes = new Uint8Array(input.buffer, input.byteOffset, input.byteLength);
    if (bytes.byteLength > MAX_BYTES) throw new RangeError("Use the native validator above 256 MiB.");
    return bytes;
}

const bits = new Map([["excerpts", 1], ["accessibility", 2], ["dependencies", 4]]);
function flagsFor(options) {
    if (!options || typeof options !== "object" || Array.isArray(options))
        throw new TypeError("Pass a validation options object.");
    let flags = 0;
    for (const [key, value] of Object.entries(options)) {
        if (value === undefined && bits.has(key)) continue;
        if (!bits.has(key) || typeof value !== "boolean") throw new TypeError("Unknown or non-boolean option.");
        if (value) flags |= bits.get(key);
    }
    return flags;
}

function openSession(engine) {
    const session = engine._epublint_session_new();
    if (!session) throw new Error("Could not create an EPUBLint session.");

    function checkOpen() {
        if (!engine) throw new Error("The EPUBLint session has been closed.");
    }

    function validate(input, options = {}) {
        const flags = flagsFor(options);
        const bytes = view(input);
        checkOpen();
        const ptr = engine._malloc(bytes.byteLength || 1);
        if (!ptr) throw new Error("Out of WebAssembly memory.");
        let report;
        try {
            engine.HEAPU8.set(bytes, ptr);
            report = engine._epublint_validate_bytes_ex(session, ptr, bytes.byteLength, flags);
        } finally {
            engine._free(ptr);
        }
        if (!report) throw new Error("EPUBLint could not return a report.");
        try {
            const status = engine._epublint_status(report);
            const json = engine._epublint_json(report);
            if (!json) throw new Error("Could not serialize the EPUBLint report.");
            const data = JSON.parse(engine.UTF8ToString(json));
            return { status, valid: status === 0, complete: data.validation.complete, report: data,
                cacheHits: engine._epublint_cache_hits(report) };
        } finally {
            engine._epublint_report_free(report);
        }
    }

    return {
        validate,
        reset() {
            checkOpen();
            engine._epublint_session_reset(session);
        },
        close() {
            if (engine) engine._epublint_session_free(session);
            engine = null;
        },
    };
}

async function createValidator() {
    return openSession(await createEngine());
}

// Each one-shot call still gets a fresh session. Share the WebAssembly
// runtime for small books so a loop doesn't have to decode it each time.
// A large book should not leave a large high-water mark on the process.
let runtime;
async function validate(input, options) {
    const pending = runtime ??= createEngine();
    let keep = false;
    try {
        const engine = await pending;
        const checker = openSession(engine);
        try {
            const result = checker.validate(input, options);
            keep = engine.HEAPU8.byteLength <= 32 * 1024 * 1024;
            return result;
        } finally {
            checker.close();
        }
    } finally {
        if (!keep && runtime === pending) runtime = undefined;
    }
}

module.exports = { validate, createValidator, MAX_BYTES };
