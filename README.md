# EPUBLint

An independent EPUB 2 and EPUB 3 validator for editors, export pipelines and
command-line use. Written in C++23 and licensed under MIT.

**Early release.** Coverage is still growing. Use
[EPUBCheck](https://www.w3.org/publishing/epubcheck/) for final conformance
checks. A clean EPUBLint report only covers the implemented rules.

## Quick start

Use CMake 3.24 or newer, a C++23 compiler and Python 3.9+ for tests. The default build downloads
checksum-pinned dependencies. Use the system dependencies option for offline builds.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
build/epublint book.epub
build/epublint book.epub --json report.json --quiet
build/epublint --jobs 4 --json - one.epub two.epub
build/epublint --incremental --stats export-1.epub export-2.epub
```

On multi-configuration generators, look in `build/Release`. Exit codes are 0 for a check
without errors, 1 for errors or fatal findings, and 2 for an invocation or I/O failure.
Batch JSON is newline-delimited, in input order. For embedding, use the
[C API](include/epublint/epublint.h) or the [C++ wrapper](include/epublint/epublint.hpp).

## Design

- Read the ZIP directory once. Verify paths and local headers before processing
  resources. Reuse decompression buffers and stream large entries in small blocks
  to keep memory independent of the size of a cover or audio track.
- Drive native rules from namespace-aware XML events. Discard prose as it passes.
  Keep compact summaries of IDs, links, document features and diagnostics.
- Resolve references after all targets are known. A shared stylesheet is parsed
  once. A link to a later chapter can be checked without reopening either chapter.
- Give applications a synchronous C ABI for file paths and in-memory exports.
  Keep process startup, threads and JSON formatting optional.
- Test against the [EPUB specification](https://www.w3.org/TR/epub-33/), real
  publications and deliberately broken inputs. Compare correctness alongside
  wall time and peak resident memory.

## Test tooling

The optional tools run separately from the native validator. No books are bundled.
Use `python3 tools/pack.py SOURCE OUTPUT` on a local tree of expanded publications
to create numbered ZIPs and print their paths. The output directory must be fresh.
Pass one path per line to a warmed instance of EPUBCheck 5.4.0 with JDK 17 or later.

```sh
mkdir -p build/oracle
javac -cp "$JAR" -d build/oracle tools/Oracle.java
java -cp "build/oracle:$JAR" Oracle < paths.txt
```

Each row contains elapsed nanoseconds, a tab, then comma-separated severity and
message ID pairs. Keep paths, books and individual findings private unless their
owners explicitly permit redistribution.

## License

[MIT](LICENSE). The default build links the libraries listed in
[third-party notices](THIRD_PARTY.md).
