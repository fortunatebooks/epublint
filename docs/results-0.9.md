# Will an older editor still work?

We tried a library upgrade the way an editor would see it. We unpacked the Mac SDKs from [0.1.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.1.0) and [0.8.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.8.0) and built the C, C++ and Rust examples from each one. We ran each program with its own library, replaced the library with 0.9.0 and ran it again.

All six executables kept the same SHA-256 throughout the test. Both sets of C exports were present in the new library. Each program returned the expected status for a clean book, a broken link, a truncated ZIP and a missing file. The broken link still produced `RSC-012`. The C++ and Rust reports named the new library. That's 24 checks after the upgrade, plus the same 24 on the originals.

This covers the calls those examples make on Apple Silicon. If you embed EPUBLint, try an upgrade with your own application too. The [test script](../tools/check_abi.py) and [instructions](embedding.md#upgrading-a-library) are in the repository.

## When the checks stop early

One of our most useful test books has an encrypted chapter. The validator can check the ZIP and the package. It can see the link from the table of contents. It can't see which links start in that chapter, or whether the chapter contains the target of a link.

The [report](report.md) gives this book a warning and marks the check incomplete. The browser, Mac app and VS Code all show **Check incomplete**. An automated build can require `complete` as well as a zero exit status. There’s a [GitHub Actions example](integrations.md#github-actions).

Another generated example has 1,100 errors. Checking finishes and the report gives the full count. It keeps the details of 1,000. Sampling the messages saves memory without hiding whether the validator got to the end.

We added [regression tests](../tests/report.py) for several other cases that came up in review.

* A stylesheet declared as `text/css; charset=utf-8` used to bypass the CSS checks. We now choose the parser using the base media type. We still read audio codec parameters when checking fallback support.
* A damaged [rendition mapping document](https://www.w3.org/TR/epub-multi-rend-11/) in a single-rendition book could escape the ZIP check. We now read it even for a single package. The [archive test](../tests/archives.py) puts the same incorrect checksum in both ZIP headers so that reading the file is the only way to catch it.
* A second package with [a malformed declaration](https://www.w3.org/TR/epub-33/#sec-container.xml-rootfile-elem) could disappear from the result. Reading the first package successfully can no longer hide an unreadable rendition.

## Checking the report itself

We took the [955 inputs used for the platform comparison](results-0.7.md#comparing-platforms-and-speed) and checked all eight combinations of accessibility, excerpts and dependency reporting.

All 7,640 reports passed the [v1 schema](../schema/report-v1.schema.json) and consistency checks. Of those, 7,304 were complete. The other 336 explained what prevented the validator from finishing. A report can be complete even when it lists errors in the book.

The native and WebAssembly builds agreed on all 7,640 JSON results. Windows and macOS produced identical JSON for all 7,640 after stripping the line ending. We also compared both archive readers on 779 public inputs and the same eight settings. All 6,232 pairs matched.

## Why four warnings appeared

The [EPUBCheck 5.4.0 tests](https://github.com/w3c/epubcheck/tree/v5.4.0/src/test/resources) turned up something unexpected. After we fixed the handling of media type parameters, four additional books produced a header warning. We checked the audio files with SHA-256. All four were the same 10,363 bytes. Three package documents declared MP4 and one declared Ogg. Both `file` and `ffprobe` identified the contents as MPEG audio, with `ffprobe` reporting MP3.

We kept the warning. That's why the number of matching diagnostic sets dropped by four without changing a single verdict.

| Source | Books | EPUBCheck rejected | Same verdict | Same IDs and severities | Same counts too |
| --- | ---: | ---: | ---: | ---: | ---: |
| EPUBCheck expanded | 454 | 222 | 454 | 438 | 436 |
| EPUBCheck original archives | 24 | 14 | 24 | 24 | 24 |
| W3C EPUB tests | 209 | 30 | 209 | 206 | 204 |
| IDPF samples | 45 | 4 | 44 | 42 | 41 |
| **Total** | **732** | **270** | **731** | **710** | **705** |

The one verdict difference is the [invalid UTF-8 in a stylesheet comment](results-0.7.md). The separate [DAISY and Readium set](results-0.7.md) had 47 matching verdicts, 44 matching ID and severity sets, and 25 matches including counts.

## Repeat the tests

To repeat the report checks, install `jsonschema` as described in the [report guide](report.md#versioning). Run the following from a source checkout with one path per line in `books.txt`.

```sh
python3 tests/report.py build/epublint --require-schema
python3 tools/check_reports.py --epublint build/epublint --paths books.txt --all-options
```

See the [release table](release-results.md) for the EPUBCheck comparisons, CLI time and peak memory.
