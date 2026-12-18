
// One worker per check. Closing it releases the file bytes and WebAssembly heap.
self.onmessage = async ({ data: { file, flags } }) => {
    try {
        const engine = await createEpubLint();
        const bytes = new Uint8Array(await file.arrayBuffer());
        const ptr = engine._malloc(Math.max(1, bytes.length));
        if (!ptr) throw new Error();
        let report;
        try {
            engine.HEAPU8.set(bytes, ptr);
            report = engine._epublint_validate_bytes_ex(0, ptr, bytes.length, flags);
        } finally {
            engine._free(ptr);
        }
        if (!report) throw new Error();
        try {
            if (engine._epublint_status(report) === 2) throw new Error();
            const json = engine._epublint_json(report);
            if (!json) throw new Error();
            self.postMessage(JSON.parse(engine.UTF8ToString(json)));
        } finally {
            engine._epublint_report_free(report);
        }
    } catch {
        self.postMessage(null);
    }
};
