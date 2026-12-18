"use strict";
const fs = require("node:fs");

// Bound the input before allocating, even when a file grows while being read.
module.exports = function readBook(file, limit) {
    const fd = fs.openSync(file, fs.constants.O_RDONLY | fs.constants.O_NONBLOCK);
    try {
        const stat = fs.fstatSync(fd);
        if (!stat.isFile()) throw new Error("Choose one EPUB file.");
        if (stat.size > limit) throw new Error("Use the native validator for books above 256 MiB.");
        const data = Buffer.alloc(stat.size);
        let pos = 0;
        while (pos < data.length) {
            const n = fs.readSync(fd, data, pos, data.length - pos, pos);
            if (!n) throw new Error("The file changed during validation.");
            pos += n;
        }
        const end = fs.fstatSync(fd);
        if (end.size !== stat.size || end.mtimeMs !== stat.mtimeMs)
            throw new Error("The file changed during validation.");
        return data;
    } finally {
        fs.closeSync(fd);
    }
};
