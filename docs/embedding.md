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
| 0 | No errors or fatal findings | Present any warnings. |
| 1 | An error or fatal finding | Present the report, including limits that prevented completion. |
| 2 | Invocation, I/O or internal failure | Report a failed check. Do not present the book as valid. |

A batch returns the highest status. Each line of `--json -` is one complete
report in input order. `--stats` uses standard error. Reports have the following
shape, with illustrative message text and positions.

```json
{
  "checker": {
    "checkerName": "EPUBLint",
    "checkerVersion": "EPUBLint 0.4.0",
    "nFatal": 0,
    "nError": 1,
    "nWarning": 0
  },
  "messages": [{
    "ID": "RSC-012",
    "severity": "ERROR",
    "message": "No ID \"start\" in \"text.xhtml\".",
    "locations": [{"path": "nav.xhtml", "line": 5, "column": 9}]
  }]
}
```

Use the three integer totals for counts. `checker.messagesTruncated` is true
when details hit the sample limit. A location can have just a path, and
`locations` can be empty. Display paths and messages as plain text. They may
contain untrusted book text. Compare IDs and severities, since English messages
can change. In default mode, consumers of this subset of EPUBCheck JSON can keep
their parser. Label the checker using `checkerVersion`.

### Optional accessibility checks

Pass `EPUBLINT_ACCESSIBILITY` to either C function ending in `_ex`.
You can combine it with `EPUBLINT_EXCERPTS` using bitwise OR.
The Rust wrapper exposes `Options` through `Session::file_with` and
`Session::bytes_with`. This wrapper links to the 0.3 or newer
library. The accessibility flag requires 0.4. Earlier versions that support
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

## Link C or C++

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
  to keep each library validation on the calling thread.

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
