# EPUBLint

[![Build and test](https://github.com/fortunatebooks/epublint/actions/workflows/ci.yml/badge.svg)](https://github.com/fortunatebooks/epublint/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
Faster more efficient EPUB validation.

Find broken links, markup errors and packaging problems in EPUB 2 and
EPUB 3 books. Drop a book into the Mac app or your browser, run a batch
in the terminal or validate an export inside your editor. All work offline.

We set out to build a fully open-source EPUB checker that runs much faster
and uses much less memory than [EPUBCheck](https://www.w3.org/publishing/epubcheck/).
We chose the [MIT licence](LICENSE), a more permissive option than
[epubveri’s AGPL](https://github.com/veripublica/epubveri/blob/main/LICENSING.md),
so developers can ship EPUBLint in both open-source and proprietary apps.

[Compare all three validators](#measured-results) · **Proudly used inside [Bookshift Studio](https://bookshiftstudio.com).**

## Check your first book

**[Download EPUBLint for your browser](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint.html)**
and open the saved HTML file. Drop an EPUB onto the page or choose
**Try a sample with a broken link**. No installation or upload is needed.
You can save the results as a text file to share with an editor.
The browser version checks one book at a time, up to 256 MiB.

[![The offline validator with a file picker and a built-in example](docs/browser-start.png)](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint.html)

### A tiny Mac app

[Download EPUBLint for Mac](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-macos-app.zip)
for macOS 13 or later. Unzip it and drag EPUBLint into Applications.
Drop a book onto the window or press **⌘O**. The [Mac app](docs/mac.md)
shows the result, where each problem occurs and what you can do about it.
You can copy the report or save it for your editor.

[<img src="docs/mac-start.png" alt="The Mac window with its drop area and optional accessibility check" width="480">](docs/mac.md)

## Native downloads

Choose your computer below, extract the archive, then open a terminal
in the folder containing the program. Try the included sample first.

| Computer | Download | First command |
| --- | --- | --- |
| macOS | [Apple silicon and Intel](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-macos-universal.tar.gz) | `./epublint sample.epub` |
| Windows | [x64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-windows-x64.zip) · [Arm64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-windows-arm64.zip) | `.\epublint.exe sample.epub` |
| Linux | [x64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-linux-x64.tar.gz) · [Arm64](https://github.com/fortunatebooks/epublint/releases/latest/download/epublint-linux-arm64.tar.gz) | `./epublint sample.epub` |

Each package includes the standalone executable and an optional developer
SDK with a native shared library, C and C++ headers, and Rust and Python
bindings. The Mac app and native binaries are signed and notarized.
Windows binaries are unsigned. See
[setup instructions and checksums](docs/downloads.md) or
[all releases](https://github.com/fortunatebooks/epublint/releases).

### Use it in your workflow

* [Python](docs/integrations.md#python) and [Node.js](docs/integrations.md#nodejs) packages include the engine.
* [VS Code](docs/integrations.md#visual-studio-code) checks saved books in the editor.
* [GitHub Actions](docs/integrations.md#github-actions) can check an export during a build.
* [Debian packages](docs/downloads.md#linux) install the CLI on x64 and Arm64.
* [Repair tips](docs/integrations.md#translated-repair-tips) are available in German, Spanish and French.

**What does a pass mean?** EPUBLint found no errors in the checks it completed.
See [which rules apply to EPUB 2 and EPUB 3](docs/validation.md#epub-2-and-epub-3)
and [how to spot an incomplete check](docs/report.md). Keep
[EPUBCheck](https://www.w3.org/publishing/epubcheck/) in workflows that
need a final conformance check.

See the [development roadmap](docs/roadmap.md) for planned checks and release priorities.

## Measured results

### 100 local books

We picked 100 of 653 local books at random before timing them. On every
one of the 100, EPUBLint **finished faster and used less peak memory**
than both EPUBCheck and epubveri. All three agreed on 84 verdicts.

| Metric | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: |
| Median time | 8.03 ms | 2,419.27 ms | 34.36 ms |
| p95 time | 20.30 ms | 3,130.98 ms | 154.81 ms |
| Median peak RSS | 3.23 MiB | 258.05 MiB | 11.44 MiB |
| p95 peak RSS | 5.44 MiB | 331.83 MiB | 22.14 MiB |

We used an Apple M2 with 8 GB of RAM. Each tool ran three times per book
in a fresh process, including startup and JSON output. We took each book’s
median first. The p95 row shows the value at the 95th percentile across
books. Peak RSS measures the whole process, including Java for EPUBCheck.
We publish only aggregate results for local books.

### Public test publications

We ran each validator three times per book on the same Apple M1 with 8 GB
of RAM. The 732 inputs come from EPUBCheck, W3C and IDPF. Many are small,
deliberately broken test cases. Each run starts a fresh process, checks one
file and writes JSON. The EPUBCheck column includes starting Java.

| Metric | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: |
| Median time | 2.87 ms | 2,330.54 ms | 6.77 ms |
| p95 time | 9.95 ms | 2,695.90 ms | 14.58 ms |
| Median peak RSS | 2.38 MiB | 259.66 MiB | 6.94 MiB |
| p95 peak RSS | 3.75 MiB | 278.06 MiB | 13.67 MiB |

EPUBLint used less peak memory than both other tools on **all 732** inputs.
It finished faster than EPUBCheck on all 732 and faster than epubveri on 705.
The three validators check different sets of rules.

For an editor that keeps the checker open, the difference is smaller. In
a separate run on an M2, the median library call took **0.197 ms** for
EPUBLint and **5.775 ms** for EPUBCheck after warmup.

EPUBLint and EPUBCheck agreed on **731 of 732** verdicts, including all 687
EPUBCheck and W3C inputs. The one disagreement came from
[invalid UTF-8 in a CSS comment](docs/results-0.7.md#the-stylesheet-with-a-bad-byte).
The tools reported the same diagnostic IDs and severities on 710 books,
and the same counts on 705. They agreed on all 47 additional DAISY and
Readium verdicts.

[See the three-way results](docs/results-1.0.md), including the group with no
reported errors, [download the spreadsheet](docs/benchmark-1.0.csv) or
[compare releases](docs/release-results.md). Our
[large chapter tests](docs/results-0.8.md) show how the validator handles
long chapters, media files and damaged archives.

## Build from source

Use CMake 3.24+, a toolchain with C++23 support, and Python 3.9+ for the tests.
The default configuration downloads four release archives and verifies their
SHA-256 hashes. There is no Java or Python runtime dependency.

```sh
git clone https://github.com/fortunatebooks/epublint.git
cd epublint
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix stage
stage/bin/epublint --version
```

Use `stage/bin/epublint.exe` on Windows. The examples below assume the
executable is on your path. With a single-configuration generator, you can
also run `build/epublint` directly. A multi-configuration generator typically
puts it under `build/Release`.

## Check a book

```sh
epublint draft.epub
epublint --quiet --json report.json draft.epub
epublint --json - -- draft.epub
```

Findings include an ID, severity, message and, where available, the path
*inside* the EPUB and a one-based line and column. For example, a link pointing
to a missing section might produce the following line.

```text
  ERROR RSC-012 nav.xhtml:5:9  No ID "start" in "text.xhtml".
```

For a near miss such as `#strat`, EPUBLint can suggest the existing ID
`start`. The browser groups repeated broken links and lets you expand the
affected locations. JSON keeps each occurrence. To see the source line
locally, run `epublint --excerpts draft.epub`. This flag also includes
source text in CLI JSON, so leave it off when preparing a report to share.

Exit status **0** allows warnings, **1** indicates validation errors or a
fatal finding, and **2** means the tool could not complete the operation.
For an automated pass, also require `validation.complete` in the JSON.
An encrypted chapter, for example, can leave a check incomplete with only
a warning. Use `--json -` to reserve standard output for UTF-8 JSON.
The [report guide](docs/report.md) and [JSON schema](schema/report-v1.schema.json)
cover the fields, check groups, sample limit and compatibility rules.

### Check accessibility during editing

Select **Include accessibility checks** in the browser or run
`epublint --accessibility draft.epub`. This adds checks for image
alternatives, language, headings, landmarks, tables, ARIA and metadata.
**Review** cards ask a person to judge things like whether an image
description conveys the right information. They don't affect the exit code.

See the [comparison with Ace by DAISY](docs/accessibility.md#comparison-with-ace)
for the checks that overlap, the differences and the time and memory
measurements on 26 public and generated books.

### Check a collection

```sh
epublint --jobs 4 --json - first.epub second.epub third.epub
```

Each worker validates a book independently. Reports are written in input
order, one JSON object per line. Output buffering is limited to one report
per worker. Choose the number of workers according to available memory.
The default is one and the maximum is 64.

### Check successive edits

```sh
epublint --incremental --stats original.epub revision.epub corrected.epub
```

This keeps one session alive for the life of the process. `--stats` prints
per-book timings and the number of reused resources to standard error. The
cache is in memory and applies to consecutive revisions. Use `--jobs 1` here.
Applications can keep the session alive between exports.

### Check a draft folder

```sh
epublint --directory --dependencies --json - my-unpacked-book
```

An editor can also pass [named buffers](docs/embedding.md#check-a-draft-before-export)
straight from memory. When an ID disappears, we check incoming links from
unchanged chapters too. The optional dependency list helps you find affected
files. Run a regular check on the exported EPUB to verify the ZIP.

## Embed it

The app, browser, CLI and library share the same C++ engine. EPUBLint 1.x
keeps the [C ABI](docs/embedding.md#upgrading-a-library) and the
[JSON report format](docs/report.md#versioning) at version 1.

The [prebuilt SDK](docs/embedding.md#start-with-a-prebuilt-package) includes
a CMake package. Set `CMAKE_PREFIX_PATH` to the extracted `sdk` directory
and link the shared library from your project.

```cmake
find_package(epublint 1 CONFIG REQUIRED)
target_link_libraries(my_editor PRIVATE epublint::epublint_shared)
```

For a static build, add the source tree with `add_subdirectory` and link
`epublint::epublint`. Here’s a complete C++ example.

```cpp
#include <epublint/epublint.hpp>
#include <iostream>

int main() {
    epublint::Session editor;
    auto report = editor.validate("draft.epub");
    std::cout << epublint::json(report) << '\n';
    return epublint_status(report.get());
}
```

* [Embedding guide](docs/embedding.md) covers sidecar commands, the Rust
  worker pattern, packaging, ownership and JSON.
* [C](examples/validate.c), [C++](examples/validate.cpp) and
  [Rust](examples/validate.rs) examples are built in CI.
* The [C ABI](include/epublint/epublint.h) supports both file paths and
  immutable byte buffers. The [C++ wrapper](include/epublint/epublint.hpp)
  provides scoped ownership. No library handles have to cross a C++ ABI.

## What gets checked

| Layer | Examples of implemented checks |
| --- | --- |
| ZIP and container | First entry and mimetype, directory and local headers, file names, CRCs, package discovery and rendition selection |
| OPF package | Required metadata, identifiers, refinements, language and timestamp syntax, manifest properties, fallbacks and spine order |
| Content | XML well-formedness, namespaces, selected XHTML structure and attributes, duplicate IDs, ARIA references, fixed-layout viewports |
| Navigation and media | Tables of contents, navigation targets, EPUB 2 NCX, SVG references, SMIL overlay relationships, selected image and font signatures |
| CSS and links | Rule and declaration structure, comments, escapes, imports, URLs, missing resources, fragment targets and remote-resource restrictions |

The engine uses familiar
[EPUBCheck diagnostic IDs](https://www.w3.org/publishing/epubcheck/docs/messages/)
where a check corresponds to one of them. `LINT-` IDs describe local checks
or operational limits. There is no general RELAX NG, XPath or Schematron
interpreter. The HTML, CSS, media, accessibility and profile rules are
partial. EPUBLint does not render pages, execute scripts, fetch URLs, decrypt
protected content or certify accessibility. The [coverage guide](docs/validation.md)
explains the rules, report semantics and resource limits.

## Why it works this way

**Index the ZIP before reading content.** A bounded central directory gives
each resource an offset, size and compression method. Local headers and
entry boundaries are checked before normal content processing. Memory input
can be borrowed directly. File input uses reusable read buffers so a large
illustrated book does not have to be resident at once. When the ZIP directory
search reads the entire file, subsequent reads borrow those same bytes.

**Keep small resources fast and large resources bounded.** The XML reader
keeps a single buffer for small compressed chapters. Over 1 MiB, it
streams the text to Expat. If the packed data fits in 256 KiB, our bundled
decoder uses a 128 KiB sliding window. Otherwise zlib sends 64 KiB blocks.
We can release the prose as we collect the link targets. Other readers
can use libdeflate for entries up to 2 MiB, or up to 6 MiB if the data
compresses well and fits in a 3 MiB input buffer. Stored entries can pass
straight to the consumer.

**Verify large assets in parallel.** A font or image can have a valid
signature and damaged bytes near the end. An optional adapter to the pinned
libdeflate decoder keeps a 64-byte prefix for type checks while verifying
the entire stream, including its exact length and CRC. Each worker reuses
a 256 KiB input buffer and a 256 KiB output buffer. The output keeps the
last 32 KiB of history so matches can cross a buffer boundary. In-memory
exports already provide the input bytes and need no input buffer.

Large groups of independent binary assets can use up to three temporary
helpers alongside the caller. The caller can parse earlier documents while
those assets are being checked. The helpers finish before the call returns.
Findings are still issued in manifest order. See [the implementation
notes](docs/validation.md#large-binary-resources) for eligibility and fallback.

**Compile known rules.** The HTML vocabulary and attribute sets become
lookup tables at compile time. Each element has an index, even if it shares
structural rules with other elements. Versioned bit masks allow `colspan`
on `th` and `td` and reject it on `p`. Element flags carry ancestor constraints
through the XML event stream. Native functions handle metadata cardinality,
layout and the relationships between documents. The compiler does this work
once, with no schema initialization on each invocation.

**Keep the facts, discard the prose.** A namespace-aware Expat parser is
reset between documents. The reader consumes element events and releases
local state at the end of a chapter. A publication retains identifiers,
references, feature flags and other facts needed for later checks. CSS is
analyzed on the stylesheet itself, independently of how many chapters include
it. Unicode paths use utf8proc for normalization and case folding.

**Resolve links after parsing.** Forward links, fallbacks and overlays need
a view of the publication. A final graph pass checks them without reopening
the target documents. This also lets a changed chapter invalidate a link in
a chapter whose own bytes are unchanged.

**Reuse only verifiable work.** Incremental sessions retain selected clean
resource summaries. They compare the compressed bytes as well as the media
type, EPUB version, navigation context, method, sizes and CRC. Reusing a
timestamp or CRC alone could miss a changed resource. The container, package
and cross-document checks always run again. Stateless checks avoid cache
storage entirely.

**Make expensive output optional.** Native clients can iterate findings
without creating a JSON string. Reports own their data. The library keeps
no worker pool alive between validation calls.

## Build options

| CMake option | Top-level default | Purpose |
| --- | --- | --- |
| `EPUBLINT_BUILD_CLI` | ON | Standalone executable |
| `EPUBLINT_BUILD_SHARED` | ON | Shared C library and installed headers |
| `EPUBLINT_BUILD_TESTS` | ON | C and Python regression tests |
| `EPUBLINT_BUILD_EXAMPLES` | OFF | C and C++ sample programs |
| `EPUBLINT_LTO` | OFF | Link-time optimization in Release builds where supported |
| `EPUBLINT_BUILD_MAC_APP` | OFF | Build the [native Mac app](docs/mac.md) |
| `EPUBLINT_BUILD_WEB` | OFF | Compile the [offline browser module](docs/downloads.md#build-and-test-the-browser-edition) with Emscripten |
| `EPUBLINT_SYSTEM_DEPS` | OFF | Use installed Expat 2.6+, zlib, libdeflate and utf8proc |
| `EPUBLINT_WINDOWED_INFLATE` | ON | Use the bundled decoder for large XML and binary resources, with optional helpers for binary data |

As a CMake subproject only the static library is enabled by default. For an
offline system build, use `-DEPUBLINT_SYSTEM_DEPS=ON` and provide `pkg-config`
entries for `libdeflate` and `libutf8proc`. For pinned offline builds, point
`FETCHCONTENT_SOURCE_DIR_EXPAT`, `FETCHCONTENT_SOURCE_DIR_LIBDEFLATE`,
`FETCHCONTENT_SOURCE_DIR_UTF8PROC` and `FETCHCONTENT_SOURCE_DIR_ZLIB` at
the corresponding unpacked source directories. Release URLs and hashes live
in [Dependencies.cmake](cmake/Dependencies.cmake).

## Tests and measurements

Tests generate original miniature books with placeholder text at runtime.
External validation tools, sample publications, user books and individual
reports are never required to build the project.

* [CLI benchmark](tools/benchmark.py) compares EPUBLint with epubveri and,
  with `--epubcheck-jar`, EPUBCheck. It measures wall time, CPU time and
  peak RSS for each fresh process on macOS or Linux.
* [Mode comparison](tools/check_modes.py) checks complete CLI reports against
  stateless and incremental library calls on the same inputs.
* [Report tests](tools/check_reports.py) verify the schema and check totals,
  coverage and dependencies across all eight combinations of report options.
* [Runtime upgrade tests](tools/check_abi.py) build C, C++ and Rust clients
  with an older SDK and rerun them against a newer shared library.
* [Editor benchmark](tools/session_benchmark.py) alternates revisions of a
  synthetic 100-chapter book and checks the cached report against a fresh one.
* [Batch benchmark](tools/batch_benchmark.py) measures native calls alongside
  checks in a warmed JVM using the [EPUBCheck harness](tools/Oracle.java).
  [compare.py](tools/compare.py) compares verdicts, diagnostic sets and counts.
  [pack.py](tools/pack.py) packages expanded test trees.

When reporting a bug, a minimal generated input, the version, expected
result and actual diagnostic IDs are usually enough. Please keep private
publications, local paths and unredacted reports out of issues and commits.

## License

[MIT](LICENSE). When distributing a build, include the
[third-party notices](THIRD_PARTY.md) for linked dependencies.
