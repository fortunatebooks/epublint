# Validation and performance results

Measured on 17 December 2026 with a Release build of [EPUBLint 0.1.0 at
`e8a6f5e`](https://github.com/fortunatebooks/epublint/commit/e8a6f5e6be5a836eb4eeb0b7ac39ecdf0e4ddbbc), link-time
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

Each cell lists **EPUBLint / epubveri**. We ran EPUBLint and the separately
installed epubveri 0.58.0+b1bf131 three times each per input, for 8,316 timed
process launches. The three input groups ran separately. Both commands
wrote JSON to the null device. Times include startup, file access, validation,
reporting and exit. A seeded shuffle changes the order of books and tools.
The OS file cache was left enabled.

| Inputs | Books | Median ms | p95 ms | Median peak MiB | p95 peak MiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| EPUBCheck and W3C | 687 | 2.657 / 7.121 | 5.427 / 11.247 | 1.922 / 6.656 | 2.484 / 8.094 |
| EPUBCheck and W3C, same verdict | 667 | 2.654 / 7.121 | 5.640 / 11.280 | 1.922 / 6.656 | 2.484 / 8.109 |
| EPUBCheck and W3C, both accepted | 407 | 2.693 / 7.601 | 11.723 / 11.662 | 1.922 / 6.688 | 2.500 / 10.703 |
| IDPF | 45 | 7.891 / 18.587 | 81.754 / 328.848 | 3.062 / 10.531 | 6.828 / 38.938 |
| IDPF, both accepted | 40 | 6.687 / 18.524 | 81.754 / 328.848 | 3.039 / 10.375 | 6.828 / 38.938 |
| Local | 654 | 6.997 / 30.281 | 33.485 / 151.291 | 2.852 / 10.984 | 5.891 / 22.781 |
| Local, same verdict | 545 | 6.245 / 27.099 | 27.758 / 145.300 | 2.672 / 10.406 | 5.562 / 20.312 |
| Local, both accepted | 264 | 6.868 / 40.043 | 27.904 / 159.544 | 3.141 / 11.203 | 5.891 / 20.312 |

For each book we used the median of three runs. The table shows medians
and nearest-rank 95th percentiles across those per-book values. Peak
resident set size (RSS) comes from `wait4` for each child process.

* EPUBLint used less peak memory on all 1,386 inputs. It was faster on 664
  of 687 EPUBCheck and W3C inputs, 40 of 45 IDPF samples and 650 of 654
  local EPUBs.
* The same-verdict rows keep only inputs where both processes agreed on
  acceptance or rejection. Both tools agreed on all IDPF verdicts. The
  both-accepted rows include books with warnings.
* EPUBLint took longer on 32 inputs. Its p95 time was slightly higher
  on the 407 EPUBCheck and W3C inputs both tools accepted. Large compressed
  media can be expensive because EPUBLint consumes the whole stream for CRC
  verification. The validators implement different rule sets. Results
  depend on hardware, background load and book mix.

## Batch checks with a warm JVM

A separate run measured the 732 public inputs in one shuffled order with
both libraries. Each process first checked 20 inputs for warmup. We excluded
those calls from the results and then timed one pass through all inputs.

| Validator | Median | p95 | Sum of timed calls |
| --- | ---: | ---: | ---: |
| EPUBLint | 0.221 ms | 10.546 ms | 1.856 s |
| EPUBCheck 5.4.0 | 6.373 ms | 92.038 ms | 20.668 s |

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

## Repeated edits

A synthetic book has 100 chapters of 60 paragraphs each, a navigation document
and one 101,308-byte stylesheet shared by every chapter. Two exports differ
by a single edit in chapter 37. After priming the session we alternated the
exports 101 times and compared every JSON report with a fresh validation.

| Mode | Median | 95th percentile |
| --- | ---: | ---: |
| Stateless, in memory | 6.740 ms | 7.264 ms |
| One chapter changed, in memory | 0.345 ms | 0.409 ms |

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
