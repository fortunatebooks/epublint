# Validation and performance results

Measured on 18 December 2026 with a Release build of [EPUBLint 0.1.0 at
`a514b4a`](https://github.com/fortunatebooks/epublint/commit/a514b4a4f893ee1626117bdb7e1527e41a355f20), link-time
optimization enabled, Apple Clang 21, Apple M2, 8 GB RAM and macOS 26.5.2.
These are development measurements. We used the inputs to find and fix bugs.
They cannot estimate accuracy on unseen books.

## Agreement with EPUBCheck 5.4.0

Each row compares the same whole EPUBs with the default checks in both
validators. The reference is the [EPUBCheck 5.4.0 release](https://github.com/w3c/epubcheck/releases/tag/v5.4.0)
running on Java 17. An error or fatal finding rejects the book. Warnings alone
allow it through.

| Source | Inputs | Rejected by EPUBCheck | Same verdict | Same diagnostic set | Same counts |
| --- | ---: | ---: | ---: | ---: | ---: |
| [EPUBCheck expanded fixtures](https://github.com/w3c/epubcheck/tree/v5.4.0/src/test/resources) | 454 | 222 | 454 | 440 | 430 |
| [W3C EPUB tests](https://github.com/w3c/epub-tests/tree/a5cbe27869c1dcf5c93f28852d89f735a38e14c7/tests) | 209 | 30 | 209 | 205 | 203 |
| [EPUBCheck original archives](https://github.com/w3c/epubcheck/tree/v5.4.0/src/test/resources) | 24 | 14 | 24 | 24 | 24 |
| **EPUBCheck and W3C subtotal** | **687** | **266** | **687** | **669** | **657** |
| [IDPF EPUB 3 samples](https://github.com/IDPF/epub3-samples/tree/7651e2002b631e6577fadf7e9e0692fa6efb8746/30) | 45 | 4 | 44 | 42 | 41 |
| **All public inputs** | **732** | **270** | **731** | **711** | **698** |

* A **verdict** asks only whether the book has errors. Both tools rejected
  all 270 inputs that EPUBCheck rejected. EPUBLint also rejected one IDPF
  sample because it detected invalid UTF-8 in a stylesheet comment (`CSS-004`).
* A **diagnostic set** contains distinct pairs of severity and message ID.
  **Same counts** also requires each pair to occur the same number of times.
  These comparisons ignore wording, order and locations. No public report hit
  EPUBLint's 1,000-detail limit.
* These are whole-publication checks. EPUBCheck also has tests for individual
  resources and special profiles. Some W3C publications exercise reading
  systems. This exercise measures validator agreement only. It does not run
  a reading system, award a conformance score or establish full rule coverage.

A separate local run over **654 byte-distinct EPUBs** agreed with EPUBCheck
on all 654 verdicts. We publish aggregate measurements only. Those inputs are
outside the public test data and unavailable for reproduction.

## Fresh command-line processes

**Three-way comparison added with 1.0.** We repeated the public test groups on an Apple M1 with all three tools, including a fresh JVM for each EPUBCheck run. These are [new measurements](results-1.0.md). The original 0.1 experiment below ran on an M2 and timed the two native commands.

| Inputs | Median | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: | ---: |
| 687 EPUBCheck and W3C | time (ms) | 2.85 | 2,322.29 | 6.68 |
| 687 EPUBCheck and W3C | peak RSS (MiB) | 2.36 | 258.55 | 6.92 |
| 45 IDPF | time (ms) | 8.16 | 2,636.23 | 17.84 |
| 45 IDPF | peak RSS (MiB) | 3.55 | 270.42 | 10.88 |

<details>
<summary>Original 0.1 measurements, including the 95th percentiles</summary>

Each cell lists **EPUBLint / epubveri**. We ran EPUBLint and the separately
installed epubveri 0.58.0+b1bf131 three times each per input, for 8,316 timed
process launches. The three input groups ran separately. Both commands
wrote JSON to the null device. Times include startup, file access, validation,
reporting and exit. A seeded shuffle changes the order of books and tools.
The OS file cache was left enabled.

| Inputs | Books | Median ms | p95 ms | Median peak MiB | p95 peak MiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| EPUBCheck and W3C | 687 | 2.097 / 5.836 | 3.260 / 8.926 | 1.953 / 6.656 | 2.500 / 8.094 |
| EPUBCheck and W3C, same verdict | 667 | 2.096 / 5.836 | 3.299 / 8.927 | 1.953 / 6.641 | 2.500 / 8.094 |
| EPUBCheck and W3C, both accepted | 407 | 2.110 / 5.945 | 5.862 / 9.151 | 1.953 / 6.672 | 2.516 / 10.797 |
| IDPF | 45 | 6.140 / 16.560 | 59.333 / 329.522 | 3.141 / 10.453 | 4.594 / 39.109 |
| IDPF, both accepted | 40 | 5.920 / 16.289 | 59.333 / 329.522 | 3.141 / 10.406 | 4.594 / 39.109 |
| Local | 654 | 6.471 / 28.444 | 27.175 / 138.540 | 2.875 / 10.953 | 4.875 / 22.688 |
| Local, same verdict | 545 | 5.663 / 25.461 | 20.742 / 138.396 | 2.672 / 10.344 | 4.625 / 20.156 |
| Local, both accepted | 264 | 6.305 / 37.955 | 20.462 / 151.050 | 3.141 / 11.188 | 4.656 / 20.203 |

For each book we used the median of three runs. The table shows medians
and nearest-rank 95th percentiles across those per-book values. Peak
resident set size (RSS) comes from `wait4` for each child process.

* EPUBLint used less peak memory on all 1,386 inputs. It was faster on 668
  of 687 EPUBCheck and W3C inputs, 44 of 45 IDPF samples and 652 of 654
  local EPUBs.
* The same-verdict rows keep only inputs where both processes agreed on
  acceptance or rejection. Both tools agreed on all IDPF verdicts. The
  both-accepted rows include books with warnings.
* EPUBLint took longer on 22 inputs. It had lower median and p95 time and
  peak RSS in every row above. These are elapsed times. A single EPUBLint
  invocation can use several CPU cores to check binary assets. Equal wall
  time does not imply equal CPU use. Rule coverage also differs.

</details>

### What changed for large compressed assets

[The previous run](https://github.com/fortunatebooks/epublint/blob/4d89b74/docs/results.md)
had four local inputs where EPUBLint took longer. With one warmup and
21 shuffled pairs per input, only one slowdown reproduced. Profiling that
case attributed about 92% of validation time to Deflate decompression.
The new [bounded decoder](validation.md#large-binary-resources) can overlap
that work with parsing and other independent checks.

| Four selected inputs | Faster in paired trials | Median ms | Median peak MiB |
| --- | ---: | ---: | ---: |
| Previous build, 21 pairs each | 63 / 84 | 72.45 / 85.88 | 5.13 / 48.92 |
| Updated build, 31 pairs each | 114 / 124 | 20.53 / 87.04 | 4.83 / 48.97 |

The same fresh-process commands used one warmup per input and a seeded
shuffle (1234). The table summarizes the four per-input medians, with
EPUBLint first. The updated build had the lower median time for each of
the four in that retest. Two still lost in the shorter, mixed-corpus run.
Selection and run-to-run variation matter here. The whole-corpus table
above is the better guide to general performance.

The optimization still checks the end of each stream. The
[archive regressions](../tests/archives.py) include generated dummy font
data, damage near the end of a compressed member, a wrong CRC in both ZIP
headers and incorrect expanded lengths. Before and after the optimization
all 2,046 saved test reports were identical, including 660 additional
cases made by wrapping individual EPUBCheck resources in test publications.
Those cases are outside the timing and agreement tables.

## Batch checks with a warm JVM

A separate run measured the 732 public inputs in one shuffled order with
both libraries. Each process first checked 20 inputs for warmup. We excluded
those calls from the results and then timed one pass through all inputs.

| Validator | Median | p95 | Sum of timed calls |
| --- | ---: | ---: | ---: |
| EPUBLint | 0.197 ms | 7.662 ms | 1.228 s |
| EPUBCheck 5.4.0 | 5.556 ms | 70.697 ms | 18.333 s |

EPUBCheck ran first in a single JVM. The harness constructed an `EpubCheck`
and a report per file and collected IDs and severities. The native run
called `epublint_validate_file` without a session for each file. Neither
timing includes process startup, JSON serialization or printing. Both
include file access. The filesystem cache was left enabled. The two runs
agreed on 731 verdicts.

## Consistency across validation modes

Across the 732 public and 654 local inputs, **4,158 JSON report comparisons
matched byte for byte**, including the totals and any detail truncation. For each book we used a batch CLI
report as the reference and compared three library calls against it. The
first validated bytes without a session. The second used bytes with an
editing session carried over from the previous book. The third opened the
same file in that session, exercising cache reuse. The check also verifies
exit status against each report's totals. This tests consistency between
modes. All modes share the same rule implementation.

The [WebAssembly module](downloads.md#build-and-test-the-browser-edition)
built with Emscripten 7.0.5 was also checked locally in Node.js on all
2,046 inputs, including the 660 extra tests. The parsed JSON matched the
native file reports on all 2,046. The timings above are for native builds.

## Repeated edits

A synthetic book has 100 chapters of 60 paragraphs each, a navigation document
and one 101,308-byte stylesheet shared by every chapter. Two exports differ
by a single edit in chapter 37. After priming the session we alternated the
exports 101 times and compared every JSON report with a fresh validation.

| Mode | Median | 95th percentile |
| --- | ---: | ---: |
| Stateless, in memory | 6.409 ms | 6.528 ms |
| One chapter changed, in memory | 0.312 ms | 0.340 ms |

Each edit reused 101 summaries, covering the 99 unchanged chapters, navigation
and stylesheet. The container, package and cross-document checks still ran.
All 101 report comparisons passed. Timings cover the native validation call.
They exclude EPUB generation, process startup and JSON serialization.
The [generator](../tests/books.py) uses original placeholder text.

## Reproduce the measurements

Build from the repository root. Commands below use a POSIX shell, Python 3,
a JDK and a single-configuration CMake generator.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEPUBLINT_LTO=ON
cmake --build build --config Release
ctest --test-dir build --output-on-failure
python3 tools/session_benchmark.py build/libepublint.dylib  # .so on Linux
```

Download the [EPUBCheck source](https://github.com/w3c/epubcheck/tree/v5.4.0),
[W3C tests](https://github.com/w3c/epub-tests/tree/a5cbe27869c1dcf5c93f28852d89f735a38e14c7)
and [IDPF samples](https://github.com/IDPF/epub3-samples/tree/7651e2002b631e6577fadf7e9e0692fa6efb8746)
at those revisions. Set `CHECK_SRC`, `W3C_SRC` and `IDPF_SRC` to their
unpacked root directories. Set `JAR` to `epubcheck.jar` in the separately
unpacked 5.4.0 binary release, retaining its sibling libraries.

Use a fresh output directory for each run. [pack.py](../tools/pack.py)
selects roots containing `META-INF/container.xml`, puts an existing `mimetype`
first and uncompressed, and deflates the remaining files in sorted order.
Keep the 24 original archives separate to preserve deliberately damaged ZIPs.

```sh
mkdir -p build/oracle
work=$(mktemp -d)
resources="$CHECK_SRC/src/test/resources"
python3 tools/pack.py "$resources" "$work/expanded" > "$work/expanded.paths"
python3 tools/pack.py "$W3C_SRC/tests" "$work/w3c" > "$work/w3c.paths"
python3 tools/pack.py "$IDPF_SRC/30" "$work/idpf" > "$work/idpf.paths"
python3 - "$resources" > "$work/archives.paths" <<'PY'
from pathlib import Path
import sys
for p in sorted(Path(sys.argv[1]).rglob("*")):
    if p.is_file() and p.suffix == ".epub":
        print(p.resolve())
PY

javac -cp "$JAR" -d build/oracle tools/Oracle.java
for group in expanded w3c archives idpf; do
    java -Xmx384m -XX:ActiveProcessorCount=1 -XX:+UseSerialGC \
        -Djava.awt.headless=true -Djavax.xml.accessExternalDTD= \
        -Djavax.xml.accessExternalSchema= -cp "build/oracle:$JAR" Oracle \
        < "$work/$group.paths" > "$work/$group.tsv"
    python3 tools/compare.py --epublint build/epublint \
        --oracle "$work/$group.tsv" --paths "$work/$group.paths"
done
```

[Oracle.java](../tools/Oracle.java) keeps the JVM alive across the input list.
Its output records elapsed nanoseconds and diagnostic codes in input order.
[compare.py](../tools/compare.py) needs that same order. Add
`--require-verdict-match` to fail on a single disagreement. Leave it off for
the IDPF sample comparison if you want to observe the known difference.
Reports with truncated details contribute only to the verdict comparison.

To compare with a local epubveri executable on macOS or Linux, run the
[paired benchmark](../tools/benchmark.py) after preparing the lists.

```sh
cat "$work/expanded.paths" "$work/w3c.paths" "$work/archives.paths" > "$work/checks.paths"
python3 tools/benchmark.py --epublint build/epublint --epubveri epubveri \
    --paths "$work/checks.paths" --rounds 3 --seed 2026 --require-win
```

The optional `--require-win` gate checks median and p95 time and RSS on the
full set and the same-verdict subset. The both-accepted subset is also
reported. Repeat with `$work/idpf.paths` to time the samples separately.

To [check the library and CLI](../tools/check_modes.py) on all 732 public
inputs, run the following commands. This driver loads one book's bytes at
a time and checks the output of the same build in each mode.

```sh
cat "$work/checks.paths" "$work/idpf.paths" > "$work/all.paths"
python3 tools/check_modes.py --epublint build/epublint \
    --library build/libepublint.dylib --paths "$work/all.paths"
```

To [compare the long-lived processes](../tools/batch_benchmark.py) with the
same public inputs and compiled Java harness, run the following command.

```sh
python3 tools/batch_benchmark.py --library build/libepublint.dylib \
    --classes build/oracle --jar "$JAR" --paths "$work/all.paths" --warmup 20 --seed 2026
```

Keep lists, archives and individual reports outside version control.
