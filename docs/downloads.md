# Using the downloads

Get the [latest release](https://github.com/fortunatebooks/epublint/releases/latest)
or [browse past versions](https://github.com/fortunatebooks/epublint/releases).
For a single book, use the [Mac app](mac.md) or the offline browser version.
For Python, Node, VS Code or GitHub Actions see [integrations](integrations.md).

## Check an EPUB in a browser

1. [Download epublint.html](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint.html).
   Save the file on your computer and open it in a current browser with
   JavaScript and WebAssembly enabled. You can disconnect from the internet.
2. If you want to see short source lines, select **Show source excerpts on this device** before opening a book. The setting resets after each check. The browser leaves these excerpts out of saved reports.
3. Choose **Try a sample with a broken link** to explore without a book.
   For your own book, select **Choose an EPUB** or drag it onto the page.
4. Read the findings. Expand repeated links to see every affected location. Paths refer to files **inside** the EPUB. Line and
   column numbers start at one. Click **Errors** or **Warnings** to filter
   the list. Search for an ID such as `RSC-012` or part of a filename.
5. Choose **Save text report** for a list of fixes you can send to an editor.
   It includes the selected repair tips and every listed location, even when
   you’ve filtered the screen. Choose **Save JSON** for another program.
   Check either file before sharing. Reports can contain filenames, IDs and
   attribute values from your book.
6. Fix the source, export again and use **Check another book**. The validator
   leaves your EPUB unchanged.

**Check incomplete** means the validator couldn't finish every selected
check. An encrypted chapter, for example, can cause this even if the rest
of the book has no errors. Fix the problem shown, then try a fresh export.

![EPUBLint showing the missing link target in its built-in sample](browser-report.png)

The HTML file includes the compiled validator, styles, example and licenses.
It reads one file of up to 256 MiB in a temporary worker. The worker exits
after the check or when you cancel. The page makes no network requests to
validate a book. Links to standards, the project and Bookshift Studio open external
websites only when followed.

The browser version uses the native project's in-memory C API compiled
to WebAssembly. It runs the ordinary single-threaded decoder. It needs
enough memory for the archive and validation state. For very large files,
batch work or an editor integration, use a native download.

## Use the native executable

All native archives include the command-line program, a tiny original
`sample.epub`, a quick start, licenses and a developer `sdk` folder.
The [CMake example](embedding.md#use-the-prebuilt-sdk) shows how to use
the library without rebuilding it.
You can move the program on its own. When redistributing it, include the
license and third-party notices.

### Windows

Download [x64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-windows-x64.zip)
for most Intel and AMD computers or
[Arm64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-windows-arm64.zip)
for Windows on Arm. Choose **Extract All**, open the extracted folder,
type `powershell` in the File Explorer address bar and press Enter.

```powershell
.\epublint.exe sample.epub
.\epublint.exe "My Book.epub"
```

The Windows binaries are unsigned. If your computer blocks an unsigned
download, use the browser version or [build from source](../README.md#build-from-source).

### macOS

The [universal archive](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-macos-universal.tar.gz)
includes Apple silicon and Intel code. It targets macOS 13 or later.
Double-click the archive to extract it. In Terminal, type `cd` and a
space, drag the extracted folder into Terminal, then press Return.

```sh
./epublint sample.epub
./epublint "My Book.epub"
```

The Mac app, CLI and library are signed with Developer ID and notarized.
The Mac app includes a stapled ticket. macOS may need an internet
connection the first time it checks a command-line binary.

### Linux

Run `uname -m` to check the CPU. Use
[x64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-linux-x64.tar.gz)
for `x86_64` or
[Arm64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-linux-arm64.tar.gz)
for `aarch64`. The packages are built on Ubuntu 22.04 with glibc and
libstdc++. In the download folder, use the filename for your architecture.

```sh
tar -xzf epublint-linux-x64.tar.gz
cd epublint
./epublint sample.epub
./epublint "My Book.epub"
```

The sample should print `sample.epub: no errors`. Replace `"My Book.epub"`
with your file path. Use `--help` for more options.

### Debian and Ubuntu

For a system-wide installation on Debian 12, Ubuntu 22.04 or a compatible
newer distribution, choose the `.deb` from the [release](https://github.com/fortunatebooks/epublint/releases/latest)
whose suffix matches `dpkg --print-architecture`. In the folder containing
only the downloaded package for your machine, run the following commands.

```sh
sudo apt install ./epublint_*_"$(dpkg --print-architecture)".deb
epublint --version
```

The package installs the CLI and license notices. Use the archive above
if you also need the shared library. Remove the package with
`sudo apt remove epublint`.

## Check your download

Compare the SHA-256 value of your download with the corresponding line in
[SHA256SUMS.txt](https://github.com/fortunatebooks/epublint/releases/latest/download/SHA256SUMS.txt).
Substitute the archive name if you downloaded a native version.

| Platform | Command |
| --- | --- |
| Windows PowerShell | `Get-FileHash .\epublint.html -Algorithm SHA256` |
| macOS | `shasum -a 256 epublint.html` |
| Linux | `sha256sum epublint.html` |

With the GitHub CLI you can also verify the build record for the
Windows, Linux, browser, Node and VS Code downloads. For example, run
`gh attestation verify epublint.html --repo fortunatebooks/epublint`.
The [release guide](distribution.md) explains how to build the packages,
verify signatures and generate Homebrew and WinGet files. The manifests in
`epublint-packaging.zip` are provided for maintainers.

## Build and test the browser edition

The [browser build](../.github/workflows/browser.yml) uses Emscripten 7.0.5.
From the repository root with that SDK activated, run the following commands
in Bash. Python 3.9+, CMake 3.24+ and Node.js are required.

```sh
bash tools/web_engine.sh
python3 tools/package_web.py
```

The first command compiles and tests the module. The second creates
`out/epublint.html`. For an optional end-to-end offline comparison, build the
native CLI too, make Playwright available to Node, install its Chromium
browser and run `node tests/browser.cjs out/epublint.html build/epublint`.
Set `BROWSER_ENGINE` to `firefox` or `webkit` for those engines.
The tests use generated books only.
