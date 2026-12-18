# Embedding EPUBLint

For an export pipeline, start with the command line. An editor that already has
EPUB bytes in memory can skip file I/O and process startup by calling the C ABI.
Neither route starts Java. The same validator and report format power both.

## Start with a prebuilt package

[Download the archive for your platform](downloads.md#use-the-native-executable).
The executable is at the top level. The `sdk` folder contains the shared
library, headers, Rust module and examples. In the instructions below use
`sdk/lib` and `sdk/include` in place of `stage/lib` and `stage/include`.
On Windows, put `sdk/bin/epublint.dll` alongside the application that uses
it. Distribute the license and notices from the root of the archive.

## Invoke a bundled executable

To build from source, install into a staging directory for your architecture.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
cmake --install build --config Release --prefix stage
stage/bin/epublint --quiet --json - -- draft.epub
```

The default build links the four bundled C dependencies statically. Ship the
executable from `stage/bin` and the license files from `stage/share/doc/epublint`.
Include the platform compiler runtime if required by your toolchain. The CLI
does not load the EPUBLint shared library.

For a Rust or Tauri backend, give `Command` the path to the bundled executable.
Run it off the UI thread. Passing separate arguments preserves spaces and
non-ASCII names, and `--` protects file names beginning with a dash.

```rust
use std::{io, path::Path, process::Command};

fn check(executable: &Path, book: &Path) -> io::Result<(i32, Vec<u8>)> {
    let out = Command::new(executable)
        .args(["--quiet", "--json", "-", "--"])
        .arg(book)
        .output()?;
    match out.status.code() {
        Some(code @ (0 | 1)) => Ok((code, out.stdout)),
        _ => Err(io::Error::other(String::from_utf8_lossy(&out.stderr).into_owned())),
    }
}
```

A host that already reads reports from files can pass `--json report.json`.
Choose a fresh private output path. Check the process status before reading
the file. Keep any existing timeout and input-change checks. With a timeout,
drain the pipes while waiting and terminate and reap the child on expiry.
For repeated edits, associate results with a revision and discard stale ones.

| Status | Meaning | What the host should do |
| --- | --- | --- |
| 0 | No errors or fatal findings | Check coverage and present any warnings. |
| 1 | An error or fatal finding | Present the report, including limits that prevented completion. |
| 2 | Invocation, I/O or internal failure | Report a failed check. Do not present the book as valid. |

A batch returns the highest status. Each line of `--json -` is one report
in input order. `--stats` uses standard error. Read `validation.status` and
`validation.complete` for each book. Only show a pass when the status is
zero and the check finished. A warning can mean the validator couldn't
read part of a book. The [report guide](report.md) includes an example,
the individual check states and the [JSON schema](../schema/report-v1.schema.json).

Use the integer totals in `checker` for counts. `checker.messagesTruncated`
is true when details hit the sample limit. A location can have just a path,
and `locations` can be empty. Display paths and messages as plain text.
They may contain untrusted book text. Compare IDs and severities, since
English messages can change. Label the checker using `checkerVersion`.

### Optional accessibility checks

Pass `EPUBLINT_ACCESSIBILITY` to either C function ending in `_ex`.
You can combine it with `EPUBLINT_EXCERPTS` using bitwise OR.
The Rust wrapper exposes `Options` through `Session::file_with` and
`Session::bytes_with`. Use the wrapper from your SDK. The underlying
options API first shipped in 0.3. The accessibility flag requires 0.4. Earlier versions that support
options return a tool failure for unknown flags.

In this mode, `checker.accessibility` is true. Additional errors and
warnings count toward the usual totals. `checker.nAccessibilityError`
and `checker.nAccessibilityWarning` give the respective subsets with
`A11Y-` IDs. Errors affect the exit status. `checker.nReview` counts
`REVIEW` findings, which have no effect on the exit status. Add this
EPUBLint-specific severity to strict parsers before enabling the option.
If the sample fills, an audit discards review questions first, then
warnings, then errors to make room for more severe findings. A truncated
sample can be out of order. Default checks retain the original policy,
making room for the first error and fatal finding. The [audit guide](accessibility.md) explains the `A11Y-`
codes. Treat `accessibility` as a request flag. It can also appear on a
failed check that stopped before reaching the content.

### Help for an editor

A message can include `help` and a `reference` URL. Open a reference only on
request. For broken links, use the complete `targetPath` and, for missing
IDs, `targetId` when present. Grouping by the displayed message alone risks
merging two different paths because long values are shortened for display.

An optional `suggestion` is a name to check. For `RSC-007` it is an archive
path. For `RSC-012` it is an ID in the target document, without a leading
`#`. Compute relative URLs and escaping in the editor. Always let the author
confirm the change. We prefer a unique ASCII case match, then a unique
one-byte edit or adjacent transposition. The search examines at most 65,536
candidate entries per book and skips names over 256 bytes.

The original calls still work. Pass `EPUBLINT_EXCERPTS` as the last argument
to `epublint_validate_file_ex` or `epublint_validate_bytes_ex` to add an
optional `excerpt` on each location. For the CLI, `--excerpts` affects the
terminal **and** JSON output. This option may include unpublished text.
Leave it off for logs. Even without excerpts, messages can quote names and
attribute values.

The engine rereads only files with sampled source locations. It skips
encrypted, obfuscated, non-UTF-8 and oversized sources. Each excerpt shows
up to 240 UTF-8 bytes from one line plus ellipses. Read limits are 2 MiB
per resource and 16 MiB per validation. The source bytes are never added
to session summaries by this feature.

C callers can use `epublint_get_detail` with the same report and index as
`epublint_get`. Pass `sizeof(epublint_detail)` as the final argument. Missing strings are empty. Reports own the returned strings.

## Check a draft before export

If the editor already holds the chapters, skip the trip through a ZIP writer.
Supply a complete snapshot of the publication on each call, including
`META-INF/container.xml` and the package document. You can leave out the
`mimetype` file until export. When present, it must contain exactly
`application/epub+zip`.

```sh
epublint --directory --dependencies --json - -- path/to/unpacked-book
epublint --directory --incremental --stats draft-1 draft-2
```

The equivalent C++ calls accept a directory or a list of named byte ranges.

```cpp
epublint::Report check_buffers(epublint::Session& editor,
                              std::span<const epublint_resource> snapshot) {
    return editor.validate_resources(snapshot, EPUBLINT_DEPENDENCIES);
}

epublint::Report check_folder(epublint::Session& editor, const char* folder) {
    return editor.validate_directory(folder, EPUBLINT_DEPENDENCIES);
}
```

In C, fill an array of `epublint_resource` structures with the path, pointer
and byte count. Call `epublint_validate_resources(session, entries, count, flags)`.
Use UTF-8 paths relative to the publication root with `/` separators. Each
buffer must be contiguous, and the collection can point to separate
allocations. Keep the data and paths alive and unchanged until the function
returns. For folders, use `epublint_validate_directory(session, path, flags)`.
Both functions arrived in 0.5. Use the matching SDK.

In Rust, call `session.collect_dependencies(true)` once, then
`session.resources(&entries, Options::default())` with a slice of
`(&str, &[u8])` pairs. A folder uses `session.directory(path, Options::default())`.
The dependency option persists until you turn it off, including across a reset. Read the graph from the JSON report.

Pick a folder containing just the publication. Read from a stable local
snapshot. Symbolic links, hard-linked files, junctions and special files
inside a folder cause a tool failure. On Windows, keep cloud files on this
device. Only local Cloud Files tags are eligible among
[reparse points](https://learn.microsoft.com/en-us/windows/win32/fileio/reparse-point-tags). The directory reader checks file identity, size and modification
time around each read. This cannot detect every concurrent save. Avoid
concurrent writes and discard stale reports. Save JSON **outside** the book.
For a folder supplied by someone else, use a separate low-privilege worker
and apply your normal restrictions on file access.

A directory can have at most 65,535 entries including folders and fewer
than 128 nested directories under the root. Resource names have a 16 MiB
combined budget. Each file can hold up to 256 MiB and the total is 2 GiB.
The usual parser and validation budgets still apply. Loose files can cause
fewer cache hits than the same publication in a ZIP because the 512 KiB
reuse threshold applies to the bytes as supplied. Loose binary assets use a short header read.
Every ZIP check still verifies the entire archive including binary payloads
unless a fatal problem interrupts it.

Check `checker.input` for `directory` or `resources`. Both set
`checker.archiveChecked` to `false`. A clean result says nothing about ZIP
headers, order, compression or CRCs. Always validate the final EPUB as well.

### Find other chapters affected by a change

Suppose the author removes an ID from a heading in chapter 37. We can
reuse chapter 36's list of outgoing links, but we still have to check which
of those links resolve. The validator rebuilds these relationships on every
call. The editor can use them to update its list of affected files.

With `--dependencies` or `EPUBLINT_DEPENDENCIES`, reports include a path
table and pairs of zero-based indexes, each ordered from source to target.
For example, this part of a report shows two links to chapter 37.

```json
{
  "dependencies": {
    "paths": ["nav.xhtml", "37.xhtml", "36.xhtml"],
    "links": [[0, 1], [2, 1]]
  }
}
```

The graph includes container roots, local manifest entries, package links
and local references collected from content and stylesheets. Missing targets
are useful here. It leaves out self-links, remote URLs and fragment IDs,
and combines repeated pairs. Indexes belong to one report. For C callers,
iterate `epublint_dependency_count(report)` and read the pair with
`epublint_dependency(report, i, &source, &target)`. Both UTF-8 strings live
until you free the report.

If tracking exceeds 4 MiB of paths, 65,535 names or 500,000 collected pairs,
`dependencies.truncated` and `epublint_dependencies_truncated(report)` indicate
that the list is partial. Aborted checks and fatal findings also set the
flag. Graph limits have no effect on the validation rules. Errors and
skipped documents can still leave gaps.
Use the graph as a navigation aid. Always submit the whole snapshot.

### Experiment with reopening an unchanged book

The library keeps summaries in memory for a single session. The optional
[Python experiment in the source checkout](https://github.com/fortunatebooks/epublint/blob/main/tools/recheck.py) tries a different approach across
process restarts. It remembers up to 512 fingerprints of entirely clean
EPUBs of up to 32 MiB. A reusable result needs a v1 report with
`validation.complete` set to true, a zero status and no findings. Reports
from libraries older than 0.9 are always rechecked. It runs default checks on the exact bytes hashed
and keys the result on the engine binary and platform as well. Even a
one-byte edit requires a new validation. It stores no titles, paths,
messages or book bytes. A fingerprint can still reveal whether someone has
seen a known book, so keep this file private.

```sh
python3 tools/recheck.py --library build/libepublint.dylib --cache-dir ~/.epublint-experiment draft.epub
python3 tools/recheck.py --cache-dir ~/.epublint-experiment --clear
```

Use the trusted release library for your platform and a dedicated local
directory only you can write. On Unix, use mode 0700. Use one writer at a
time. The checksum detects damage. Anyone with write access could replace
the file. This is an advisory editor shortcut. A hit returns
`reusedCleanResult: true` with no detailed report. For publication checks,
always run the validator directly.

## Link C or C++

### Use the prebuilt SDK

Starting with 1.0, there's a CMake package in each [native download](downloads.md#use-the-native-executable). Extract the archive, open a terminal in the directory containing `sample.epub`, then build the examples with CMake 3.24 or later and a C and C++ compiler.

```sh
cmake -S sdk/examples -B example-build -DCMAKE_BUILD_TYPE=Release
cmake --build example-build --config Release
ctest --test-dir example-build -C Release --output-on-failure
```

This builds two small programs against the shared library. The tests run both on the bundled synthetic book. On Windows, choose a matching compiler architecture in the first command, for example `-A ARM64` with Visual Studio and the Arm64 download.

To link your own program, add the following to your project's `CMakeLists.txt` after creating your target. Substitute its name for `my_editor`.

```cmake
find_package(epublint 1 CONFIG REQUIRED)
target_link_libraries(my_editor PRIVATE epublint::epublint_shared)
```

Set `-DCMAKE_PREFIX_PATH=/absolute/path/to/sdk` when configuring your project. The imported target supplies the header directory and Windows import definition. A C program can include `<epublint/epublint.h>` without enabling C++. For the C++ wrapper, set `target_compile_features(my_editor PRIVATE cxx_std_23)`.

When distributing the app, include the library and licenses. On Windows put the DLL next to the executable. On macOS and Linux, keep the library's versioned name and set the runtime search path for your application bundle or install directory. Try running it somewhere the original SDK is unavailable. The [example project](../examples/CMakeLists.txt) shows the Windows copy step.

### Build from source

As a CMake subproject the default target builds the static library and its link
dependencies. The CLI, examples, tests and shared library are opt-in for this use.

```cmake
add_subdirectory(vendor/epublint EXCLUDE_FROM_ALL)
target_link_libraries(my_editor PRIVATE epublint::epublint)
target_compile_features(my_editor PRIVATE cxx_std_23)
```

Use a C++ linker for a C application linking the static target. Linking the
CMake target also links its dependencies. The raw static archive alone does
not contain those libraries. For a standalone shared build, link the import
library or dynamic library from `stage/lib` and include headers from
`stage/include`. On Windows define `EPUBLINT_DLL` when consuming the DLL,
link `epublint_import.lib` and ship `epublint.dll` from `stage/bin`.

See [the C example](../examples/validate.c) for iteration without JSON and
[the C++ example](../examples/validate.cpp) for scoped ownership. A C++ editor
can retain a session for the lifetime of an open publication.

```cpp
#include <epublint/epublint.hpp>

epublint::Report preview(epublint::Session& session,
                         std::span<const std::byte> packed_epub) {
    return session.validate(packed_epub);
}
```

The [C header](../include/epublint/epublint.h) defines ABI version 1. Check
`epublint_abi_version()` at startup when loading a shared library.

* Call `epublint_validate_file` with a NUL-terminated UTF-8 path or
  `epublint_validate_bytes` with the complete ZIP. Inputs are borrowed only
  until the synchronous call returns. Keep them immutable for that interval.
* A null session makes a stateless call. Otherwise allocate a session once
  with `epublint_session_new`. Reset on project close or use
  `epublint_session_free`. Nothing is written to a disk cache.
* A null report is an internal failure. Check `epublint_status` before using
  a report. Iterate `epublint_count` retained findings with `epublint_get`,
  or call `epublint_json` for a lazily generated UTF-8 string. JSON can return
  null on failure. Zero coordinates in the C API mean unknown.
* Reports own their strings independently of the session. Copy any data you
  need to keep before `epublint_report_free`. Never free a borrowed string.
  The C++ wrapper owns the handles and throws on allocation failure.
* Each session and report supports one caller at a time. Stateless calls and
  separate sessions can run concurrently. The bundled decoder can use up to
  three extra threads across concurrent calls for large binary assets. Each
  call joins its helpers before returning. Use `-DEPUBLINT_WINDOWED_INFLATE=OFF`
  to keep each library validation on the calling thread. This also selects
  zlib for [large compressed XML documents](validation.md#large-xml-documents).

### Upgrading a library

EPUBLint 1.x keeps the C ABI at version 1. That covers the exported C
signatures, data layouts, status values and ownership rules. The
[JSON contract](report.md#versioning) has a separate version, also 1.
Use these interfaces when your application and EPUBLint update independently.
Rebuild your C++ code when changing headers.

An existing ABI 1 client can load a newer ABI 1 library for the same
platform without recompilation. Keep using its original headers or binding.
An application that starts calling a new function needs a library that
exports it. An ABI number alone won't tell you which additions are present.
Ship a matched runtime with your application or resolve optional symbols
when loading the library. Don't mix different versions of the header-only
C++ wrapper in a single build.

Since 0.9, a host can display coverage and counts without generating JSON.

```c
epublint_totals n;
if (epublint_get_totals(report, &n, sizeof n)) {
    int passed = epublint_status(report) == 0 && epublint_complete(report);
    const char *content = epublint_check_state(report, "documents");
    /* Use n.errors + n.fatal and n.warnings, even with a sample. */
}
```

`epublint_check_state` returns a static string or null for an unknown key.
Use the names in the [report guide](report.md). The C++ helpers are
`epublint::complete(report)`, `epublint::check_state(report, "documents")`
and `epublint::totals(report)`. The last two return an empty view for an
unknown key and an empty optional for a missing report, respectively.
ABI 1 freezes the layout of `epublint_totals`. An empty findings list
alone can't tell you whether a check finished. The examples in this SDK
return the validator status so scripts can apply their own coverage policy.

To test a library upgrade on macOS or Linux, unpack a **trusted** older
release for your machine. The [upgrade test](../tools/check_abi.py)
compiles that SDK's examples with `cc`, `c++` and `rustc`. It checks the
exported C symbols and runs the same three executables against both
libraries. Each one gets a good book, a broken link, a truncated file
and a missing file. From the source tree on macOS, for example,

```sh
python3 tools/check_abi.py older/epublint/sdk build/libepublint.dylib --version 1.0.0
```

On Linux use `build/libepublint.so`. Set `--version` to the new library
version. This catches loader problems and changes to the calls those
clients use. Your application's own integration tests are still valuable.

## Use the Rust binding

[bindings/rust/epublint.rs](../bindings/rust/epublint.rs) is a dependency-free
module for Rust 1.82 or newer. It checks the ABI, frees native handles with
`Drop` and ties a JSON borrow to its report. The [example](../examples/validate.rs)
takes one or more file paths. From a staged installation, run the following on
macOS or Linux.

```sh
rustc --edition=2021 examples/validate.rs -L native=stage/lib -o stage/bin/check-rust
DYLD_LIBRARY_PATH="$PWD/stage/lib" LD_LIBRARY_PATH="$PWD/stage/lib" \
  stage/bin/check-rust draft.epub next-draft.epub
```

On Windows with MSVC, use `-o stage/bin/check-rust.exe` so the DLL is next to
the executable. For a packaged app, configure the platform loader path and
sign the executable and library as required by that platform.

To embed directly, include the Rust module in your crate and point
`cargo:rustc-link-search=native=...` at the staged library directory from your
build script. Create `Session::new()` on a dedicated worker and keep it there.
Send serialized revisions to that worker. Use `session.bytes(&epub)` or
`session.file(path)`, inspect `report.status()` and parse `report.json()?`
before dropping the report. `report.cache_hits()` shows how many summaries
were reused. `session.reset()` releases cached book data without dropping
the worker. Keep an explicit final conformance step for publication workflows
that need the full EPUBCheck rule set.
