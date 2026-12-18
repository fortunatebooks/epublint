# Checking the same books with three validators

When you check a book after every edit, you notice the time you spend waiting. When you publish it, you care about the mistakes the checker missed. We measured speed and looked at the disagreements separately.

We ran EPUBLint 1.0.0, [EPUBCheck 5.4.0](https://github.com/w3c/epubcheck/releases/tag/v5.4.0) and [epubveri 0.58.0](https://github.com/veripublica/epubveri/releases/tag/v0.58.0) on the same 779 public inputs. You can [download the per-book medians](benchmark-1.0.csv) or [rebuild these tables](#repeat-the-comparison). There are no books, titles, file paths or messages in the spreadsheet.

## Opening one book at a time

We gave each validator three turns on every input, one process at a time. That's **7,011 launches**. We shuffled the books on each pass and the order of the tools for each book. The times include opening the file, checking the publication, writing JSON and exiting. For EPUBCheck that includes starting Java. [Keeping the engine open](#keeping-the-engine-open) changes the comparison considerably.

Here are the 732 inputs we have used since the first release. Many are small test cases for a single rule. A typical novel has quite a different mix of text, images and links.

| Metric | EPUBLint | EPUBCheck | epubveri |
| --- | ---: | ---: | ---: |
| Median time (ms) | 2.873 | 2330.535 | 6.768 |
| p95 time (ms) | 9.945 | 2695.899 | 14.578 |
| Median peak RSS (MiB) | 2.375 | 259.664 | 6.938 |
| p95 peak RSS (MiB) | 3.750 | 278.062 | 13.672 |
| Median CPU time (ms) | 1.849 | 5661.735 | 5.758 |
| p95 CPU time (ms) | 10.554 | 10443.089 | 13.296 |

EPUBLint took less time than EPUBCheck on **732 of 732** inputs and used less peak memory on **732**. Against epubveri the counts were **705** and **732**, respectively.

### When all three agree

On 711 of those 732 books the three tools agreed on whether to reject the book. All three returned exit status zero on 447. Warnings alone allow a zero exit status. Here are the results for the 711 matching verdicts, including rejections.

| Metric | EPUBLint | EPUBCheck | epubveri |
| --- | ---: | ---: | ---: |
| Median time (ms) | 2.873 | 2332.964 | 6.768 |
| p95 time (ms) | 9.978 | 2697.993 | 14.701 |
| Median peak RSS (MiB) | 2.375 | 259.969 | 6.922 |
| p95 peak RSS (MiB) | 3.750 | 278.203 | 13.672 |
| Median CPU time (ms) | 1.853 | 5691.747 | 5.760 |
| p95 CPU time (ms) | 10.554 | 10469.291 | 13.299 |

A checker can reject a ZIP before it reads the first chapter. These next figures use only the books for which **all three returned zero**. A zero exit code can still mean some content went unchecked. For instance, input 222 includes encryption metadata. EPUBLint returned zero and marked that check incomplete. In all, 693 of the 732 checks finished. Of the 39 incomplete checks, 38 reported errors.

| Metric | EPUBLint | EPUBCheck | epubveri |
| --- | ---: | ---: | ---: |
| Median time (ms) | 2.889 | 2343.543 | 7.117 |
| p95 time (ms) | 12.233 | 2735.859 | 18.768 |
| Median peak RSS (MiB) | 2.359 | 260.750 | 6.969 |
| p95 peak RSS (MiB) | 4.141 | 282.672 | 16.609 |
| Median CPU time (ms) | 1.877 | 5866.606 | 6.075 |
| p95 CPU time (ms) | 12.950 | 10443.089 | 16.023 |

### Where the books came from

Each entry gives the median time in milliseconds followed by the median peak memory in MiB. Row numbers refer to the [spreadsheet](benchmark-1.0.csv). The first four groups make up the 732 inputs above. The last two come from a [separate collection of 47 publications](results-0.7.md#a-second-set-of-publications).

| Source | Rows | Books | EPUBLint | EPUBCheck | epubveri |
| --- | ---: | ---: | ---: | ---: | ---: |
| EPUBCheck fixtures, packed for the test | 1–454 | 454 | 2.82 / 2.36 | 2,317.28 / 257.52 | 6.51 / 6.89 |
| EPUBCheck original archives | 455–478 | 24 | 2.48 / 2.34 | 2,291.26 / 255.27 | 6.11 / 6.83 |
| W3C EPUB tests | 479–687 | 209 | 3.11 / 2.42 | 2,336.84 / 260.70 | 8.10 / 7.92 |
| IDPF samples | 688–732 | 45 | 8.16 / 3.55 | 2,636.23 / 270.42 | 17.84 / 10.88 |
| DAISY | 733–745 | 13 | 4.40 / 2.73 | 2,461.65 / 269.52 | 14.85 / 9.55 |
| Readium | 746–779 | 34 | 3.27 / 2.50 | 2,420.49 / 265.79 | 14.54 / 9.23 |

EPUBLint used less peak memory than both other tools on **all 779** public inputs. It finished faster than EPUBCheck on all 779 and faster than epubveri on **751 of 779**. On 18 of the 28 inputs that took longer, the largest ZIP entry was an MP3 or MP4 over 1 MiB. Several of those fixtures reuse the same media. The [checksum experiment](results-0.8.md#where-we-took-longer) shows why we still read the whole stream.

## Keeping the engine open

An editor can load the library once and check a succession of books. We measured the same 732 inputs that way on an Apple M2. We warmed each library with 20 checks and excluded those calls. Then we timed one shuffled pass without generating JSON. We used the Java API and a stateless C call, with no reuse of previous results. We only tested epubveri through its command line.

| Library | Median | p95 | Time in 732 calls |
| --- | ---: | ---: | ---: |
| EPUBLint 1.0.0 | 0.197 ms | 7.882 ms | 1.126 s |
| EPUBCheck 5.4.0 | 5.775 ms | 83.484 ms | 18.690 s |

The Java test uses a 384 MiB heap limit, one visible processor and the serial garbage collector. The command-line test uses the JVM defaults for all three settings. The two experiments answer different questions. Subtracting these times would give a misleading estimate of JVM startup.

For a second export of the same book, a session can [reuse unchanged chapters](embedding.md). We changed chapter 37 of a generated 100-chapter book 101 times. The median call took 0.311 ms with a session and 6.498 ms without one. We compared each JSON report against a fresh check. All matched. The timer covers validation of bytes in memory and excludes export and serialization.

## Do the results agree?

For the 732 inputs, we compared each tool with EPUBCheck at three levels. A verdict asks whether the checker found at least one error or fatal issue. A diagnostic set also includes warnings and distinguishes the ID and severity of each finding. The last comparison requires the same number of occurrences of each pair as well. These comparisons ignore wording, location and order.

| Metric | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: |
| Books rejected | 271 | 270 | 279 |
| Same verdict as EPUBCheck | 731 | Reference | 711 |
| Same IDs and severities | 710 | Reference | 701 |
| Same counts too | 705 | Reference | 700 |

Here are the same comparisons for EPUBLint and EPUBCheck by source. The 47 additional publications are listed separately.

| Source | Books | EPUBCheck rejected | Same verdict | Same IDs and severities | Same counts too |
| --- | ---: | ---: | ---: | ---: | ---: |
| EPUBCheck expanded | 454 | 222 | 454 | 438 | 436 |
| EPUBCheck archives | 24 | 14 | 24 | 24 | 24 |
| W3C EPUB tests | 209 | 30 | 209 | 206 | 204 |
| IDPF samples | 45 | 4 | 44 | 42 | 41 |
| **Original set** | 732 | 270 | 731 | 710 | 705 |
| DAISY accessibility | 12 | 3 | 12 | 12 | 11 |
| DAISY Pipeline | 1 | 1 | 1 | 1 | 1 |
| Readium | 34 | 32 | 34 | 31 | 13 |
| **Additional set** | 47 | 36 | 47 | 44 | 25 |

EPUBLint rejected every book that EPUBCheck rejected. The one additional rejection was [bad text encoding in a stylesheet comment](results-0.7.md#the-stylesheet-with-a-bad-byte). Four disagreements about warnings arose from [the same audio file](results-0.9.md#why-four-warnings-appeared) declared as other formats. We have kept those checks.

### By EPUB version

We grouped the books by the version written on the package. A missing, unreadable, mixed or unfamiliar version stays in the last group. The comparison includes all 732 books. The last three columns count EPUBLint matches with EPUBCheck.

| Declared version | Books | EPUBCheck rejected | Same verdict | Same IDs and severities | Same counts too |
| --- | ---: | ---: | ---: | ---: | ---: |
| EPUB 2 | 42 | 25 | 42 | 41 | 41 |
| EPUB 3 | 676 | 231 | 675 | 657 | 652 |
| Unclassified | 14 | 14 | 14 | 12 | 12 |

See the [coverage guide](validation.md#epub-2-and-epub-3) for differences between EPUB 2 and EPUB 3. The set is much smaller for EPUB 2. We also ran [24 paired version examples](results-0.7.md#which-version-is-the-book) and [84 pairs of controls and defects](results-0.2.md). Those are development tests. They are outside the spreadsheet and performance figures.

On the additional 47 DAISY and Readium books, EPUBLint agreed with EPUBCheck on **47 verdicts**, **44 diagnostic sets** and **25 sets with identical counts**. In a separate check both rejected the [eight Gutenberg downloads](results-0.2.md#a-separate-check-on-eight-books). These eight share an export template and are outside the timing data.

## An extra check on local books

EPUBLint and EPUBCheck agreed on whether each of 653 distinct local books contained errors. The sets of diagnostic IDs and severities matched in 610 cases. The counts also matched in 567. Eight reports reached the detail limit, so we left them out of the detailed matches. In 14 cases EPUBLint marked the check incomplete. A verdict alone can't tell you whether a check finished.

For a separate speed comparison we chose 100 of the 653 books at random before timing them. We ran each tool in a fresh process three times per book on an M2 with 8 GB of RAM, macOS 26.5.2 and Temurin 17.0.18+8. We kept the same CLI settings, took medians per book and used seed 2026 for selection and timing. The computer was in use during the run, and we paused between groups when macOS reported memory pressure. Treat these measurements as a separate sample. Only the totals and summary statistics are public. None of these books are in the public spreadsheet.

| Metric | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: |
| Median time | 8.03 ms | 2,419.27 ms | 34.36 ms |
| p95 time | 20.30 ms | 3,130.98 ms | 154.81 ms |
| Median peak RSS | 3.23 MiB | 258.05 MiB | 11.44 MiB |
| p95 peak RSS | 5.44 MiB | 331.83 MiB | 22.14 MiB |

EPUBLint took less time and less peak memory than both other validators on all 100 books. This includes the 84 books where all three tools agreed on the verdict.

## What we tested for 1.0

* **Reports.** We checked [955 inputs under eight settings](results-0.7.md#comparing-platforms-and-speed). All 7,640 reports passed [the schema and consistency checks](report.md#versioning). Of these, 7,304 checks finished and 336 were incomplete. A completed check can still report errors.
* **Platforms.** The Windows x64 and Mac command-line reports matched across all 7,640 runs after removing the line ending. The WebAssembly build produced the same JSON values. On the 779 public inputs the [two archive readers](results-0.8.md#comparing-the-two-readers) matched on all 6,232 reports.
* **Embedding.** For each public input, we compared the CLI with a stateless call and two session calls. All 2,337 comparisons matched. We also [built clients from older SDKs](embedding.md#upgrading-a-library) on Apple Silicon. Nine C, C++ and Rust programs built with 0.1.0, 0.8.0 or 0.9.0 ran against the 1.0.0 shared library without recompilation. All 36 checks passed and the new library retained the old C symbols.
* **Bounds.** The [archive tests](../tests/archives.py) include malformed headers, damaged Deflate streams and wrong checksums. The [large publication tests](results-0.8.md#reproduce-the-tests) use generated content so anyone can run them.

## How we measured

* **Fresh processes.** Apple M1, 8 GB of RAM, macOS 27.2.1. Native arm64 executables, a CMake Release build with link-time optimization, epubveri `0.58.0+b1bf131` and Temurin 17.0.18+8 for Apple Silicon. We checked the EPUBCheck JARs and the epubveri executable against their published release archives.
* **Clock and memory.** We used `posix_spawn` and `wait4` to measure each child, with standard output and error sent to the null device. Elapsed time is wall time. CPU time adds user and system time across threads and can exceed wall time. Peak RSS is the highest resident set size of the whole child process, including its runtime. It includes more than the memory used for the book and the managed heap.
* **Aggregation.** We took the median of the three measurements for each input and metric, then computed medians and nearest-rank 95th percentiles across inputs. A p95 of 10 ms means at least 95% of the per-book measurements were at or below 10 ms. We left the OS file cache enabled and used seed 2026. Background activity and filesystem caching can affect short runs.
* **Different work.** The tools implement different rules. For example, checking the full contents of a media file against its ZIP checksum can uncover [damage beyond a valid header](results-0.8.md#where-we-took-longer). Agreement on a verdict alone cannot tell us how much of the book each checker inspected.
* **Scope.** These are selected public test publications and samples, including intentionally malformed archives. We used them to develop EPUBLint. The results aren't an estimate of error rates in published books. See [what the checks cover](validation.md) before making a release decision.

## Repeat the comparison

With Python 3.9 or later, you can use the published per-book medians on any platform. No validators or books are needed for this step.

```sh
python3 tools/benchmark_table.py docs/benchmark-1.0.csv --last 732
python3 tools/benchmark_table.py docs/benchmark-1.0.csv --first 688 --last 732
python3 tools/benchmark_table.py docs/benchmark-1.0.csv --first 733
```

For fresh measurements, use macOS or Linux. Start with the [pinned sources and build commands](results.md#reproduce-the-measurements). Prepare the [additional DAISY and Readium samples](results-0.7.md#reproduce-a-comparison) in the same work directory. Keep the original 24 ZIPs as downloaded. The commands below use the files generated by those two guides, with the extra paths and Java reports named `extra.paths` and `extra.tsv`. Keep the `lib` directory next to the official JAR. On Linux, use the `.so` suffix for the shared library.

```sh
cat "$work/expanded.paths" "$work/archives.paths" "$work/w3c.paths" "$work/idpf.paths" > "$work/public.paths"
cat "$work/expanded.tsv" "$work/archives.tsv" "$work/w3c.tsv" "$work/idpf.tsv" > "$work/public.tsv"
cat "$work/public.paths" "$work/extra.paths" > "$work/all.paths"
cat "$work/public.tsv" "$work/extra.tsv" > "$work/all.tsv"

python3 tools/benchmark.py --epublint build/epublint --epubveri epubveri \
  --epubcheck-jar "$JAR" --paths "$work/all.paths" --seed 2026 --rounds 3 \
  --progress-every 25 --raw "$work/measurements.json" --require-win
python3 tools/benchmark_table.py "$work/measurements.json" --last 732 \
  --oracle "$work/all.tsv" --csv "$work/medians.csv"
python3 tools/compare.py --epublint build/epublint --epubveri epubveri \
  --oracle "$work/public.tsv" --paths "$work/public.paths" --by-version
python3 tools/batch_benchmark.py --library build/libepublint.dylib \
  --classes build/oracle --jar "$JAR" --paths "$work/public.paths" --warmup 20
python3 tools/session_benchmark.py build/libepublint.dylib
```

The [benchmark](../tools/benchmark.py) requires a consistent status of 0 or 1 across all three runs of each book. Any other status stops the run. For example, EPUBLint status 2 signals an operational failure and cannot count as a verdict. With `--require-win`, EPUBLint must have lower median and p95 time and peak memory than each other tool, both on the whole run and on books where all the verdicts agree. Omit that flag to measure without a performance target. The [table generator](../tools/benchmark_table.py) verifies the EPUBCheck command-line verdicts against its Java library when given `--oracle`. The CSV contains the full run even when you choose a smaller range for the displayed tables.
