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

function flagsFor(options) {
    const bits = new Map([["excerpts", 1], ["accessibility", 2], ["dependencies", 4]]);
    let flags = 0;
    for (const [key, value] of Object.entries(options)) {
        if (!bits.has(key) || typeof value !== "boolean") throw new TypeError("Unknown or non-boolean option.");
        if (value) flags |= bits.get(key);
    }
    return flags;
}

async function createValidator() {
    let engine = await createEngine();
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
            return { status, valid: status === 0, report: JSON.parse(engine.UTF8ToString(json)),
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

async function validate(input, options) {
    const checker = await createValidator();
    try {
        return checker.validate(input, options);
    } finally {
        checker.close();
    }
}

module.exports = { validate, createValidator, MAX_BYTES };
