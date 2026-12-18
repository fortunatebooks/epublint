# Use EPUBLint in your tools

Each release includes [ready-to-install files](https://github.com/fortunatebooks/epublint/releases/latest).
These instructions use those files directly. Check the [download checksum](downloads.md#check-your-download)
before installing anything.

## Python

Choose one `.whl` file. Open a terminal in the download folder and run
`python -m pip install ./` followed by its filename. You can type the first
few characters of the filename and press Tab to complete it.

| Your computer | Filename ends in |
| --- | --- |
| macOS 13 or later, Intel or Apple silicon | `macosx_13_0_universal2.whl` |
| Windows x64 | `win_amd64.whl` |
| Windows Arm64 | `win_arm64.whl` |
| Linux x64 | `manylinux_2_35_x86_64.whl` |
| Linux Arm64 | `manylinux_2_35_aarch64.whl` |

Use Python 3.9 or later and a matching Python architecture. Linux builds
target glibc 2.35 and libstdc++ from GCC 12 or newer. The wheel contains
the shared library. It calls the same native code as the CLI.

```python
from epublint import validate

result = validate("draft.epub")
if not result.complete:
    print("Check incomplete")
for finding in result.messages:
    print(finding["ID"], finding["message"])
raise SystemExit(result.status)
```

For book editors, the [Python guide](../bindings/python/README.md) shows how
to check an unpacked folder, reuse a session and validate the final archive.

## Node.js

Install the [Node archive](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-node.tgz)
with `npm install ./epublint-node.tgz` in your project. It bundles TypeScript
declarations and the WebAssembly engine. Node 20 or newer is required.

```js
const { readFile } = require("node:fs/promises");
const { validate } = require("epublint");

async function main() {
    const result = await validate(await readFile("draft.epub"));
    if (!result.complete) console.warn("Check incomplete");
    console.log(result.report.messages);
    process.exitCode = result.status;
}
main().catch(error => { console.error(error); process.exitCode = 2; });
```

The archive limit for WebAssembly is 256 MiB. See the [Node guide](../bindings/js/README.md)
for incremental checks. For larger files, use a [native integration](embedding.md).

## Visual Studio Code

Download [epublint.vsix](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint.vsix).
In Extensions, open the **…** menu, select **Install from VSIX…** and choose the
file. Check the publisher and the download before trusting the extension.

Open the Command Palette and choose **EPUBLint: Check EPUB**. Pick a local
file. Look in the **EPUBLint** output channel for the findings. The second
command includes accessibility checks. You can also right-click an EPUB
in the Explorer. The extension runs the WebAssembly version on a worker
thread. It reads the saved file and never changes it.

## GitHub Actions

Add this step after your workflow has produced the file. Use a relative
path inside the workspace. To lock down the version further, replace the
tag with the release commit ID.

```yaml
- name: Check exported book
  id: epub
  uses: fortunatebooks/epublint@v1.0.0
  with:
    file: dist/book.epub
    accessibility: false
```

The Action fetches the release's Node archive, verifies the SHA-256 recorded
in the Action source, then runs it on the runner. It needs Node 24 support
in the Actions runner, network access to GitHub releases and `tar`. It sends
no book data and logs counts only. Your build already has to make the EPUB
available to the runner.

The step fails for errors and tool failures. Output `status` is 0 for no errors,
1 for errors and 2 for tool failure. Completed calls return `errors`
(including fatal findings), `warnings` and `reviews`. Check the separate
`complete` output before publishing. A check with warnings alone can leave
parts of a book unread. Add this step to require a [complete report](report.md).

```yaml
- name: Require all selected checks to finish
  if: steps.epub.outputs.complete != 'true'
  run: exit 1
```

The [smoke test](../.github/workflows/action-smoke.yml) covers a clean book,
a protected chapter and a broken link.

## Translated repair tips

Run `epublint --language es draft.epub` to see an explanation in Spanish below
each technical finding. Use `de` for German or `fr` for French. In the browser,
change **Tips** above the list of issues. The Mac app follows your preferred
language. The interface and technical messages remain in English.

The C API returns the same advice with `epublint_advice("RSC-012", "fr")`.
The pointer is static. Check for a null result if a language or code is
unknown. Diagnostic IDs, locations, status and saved JSON stay the same
in every language.
