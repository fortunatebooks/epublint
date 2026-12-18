# EPUBLint for Node.js

Install the Node archive from the [GitHub release](https://github.com/fortunatebooks/epublint/releases)
with `npm install ./epublint-node.tgz`. The package embeds the validator as
WebAssembly. It has no runtime dependencies or install scripts.

```js
const { readFile } = require("node:fs/promises");
const { validate } = require("epublint");

async function check(path) {
    const result = await validate(await readFile(path), { accessibility: true });
    console.log(result.report.messages);
    process.exitCode = result.status;
}
check("book.epub");
```

Pass a Buffer, Uint8Array or ArrayBuffer containing an EPUB of up to 256 MiB.
For edits, use `const checker = await createValidator()` from the same package.
Call `checker.validate(bytes)` synchronously for each revision. Between books
call `checker.reset()`. Release the session with `checker.close()` in a
`finally` block. Use a worker thread to keep an editor responsive.

All options default to false. `accessibility` adds accessibility checks,
`dependencies` returns local links and `excerpts` can include text from
your book in the report. Status 0 means the checks passed, 1 means there
were errors and 2 indicates a tool failure. Fatal findings mean the book
could only be checked in part. Setup or memory failures may throw.
