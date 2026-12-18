"use strict";
const { parentPort, workerData } = require("node:worker_threads");
const { validate, MAX_BYTES } = require("./index.cjs");
const readBook = require("./read.cjs");

async function run() {
    const bytes = readBook(workerData.file, MAX_BYTES);
    const { report, status } = await validate(bytes, { accessibility: workerData.accessibility });
    parentPort.postMessage({ report, status });
}

run().catch(error => {
    const message = error.message?.startsWith("Use the native validator") ? error.message :
        "Could not check this EPUB. Make sure the file is readable or try the native validator.";
    parentPort.postMessage({ error: message });
});
