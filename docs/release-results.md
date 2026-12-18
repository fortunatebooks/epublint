# Release measurements

The [0.1](results.md) and [0.2](results-0.2.md) reports describe the original experiments. From 0.3 onward we use a single list of 732 public inputs so each release has the same test. This page uses no private books.

## Agreement with EPUBCheck 5.4.0

We compare the default check, with optional audits off. An error or fatal finding rejects the book. The last two counts show where verdicts differ. A disagreement warrants investigation. Neither tool is a complete account of the standard.

| Version | Same verdict | Same IDs and severities | Same counts too | Only EPUBCheck rejected | Only EPUBLint rejected |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 731 | 713 | 700 | 0 | 1 |
| 0.4.0 | 731 | 713 | 700 | 0 | 1 |
| 0.5.0 | 731 | 713 | 700 | 0 | 1 |
| 0.6.0 | 731 | 713 | 700 | 0 | 1 |
| 0.7.0 | 731 | 714 | 709 | 0 | 1 |
| 0.8.0 | 731 | 714 | 709 | 0 | 1 |
| 0.9.0 | 731 | 710 | 705 | 0 | 1 |
| 1.0.0 | 731 | 710 | 705 | 0 | 1 |

## Command line

For the 1.0 release we measured **all three tools** in a single experiment.
These are fresh processes on an Apple M1 with 8 GB of RAM, three runs per
tool per input. The table uses the original 732 inputs. The
[full comparison](results-1.0.md) also covers 47 additional books, results
when all three returned zero and the cost of checking a book in a warm JVM.

| Metric | EPUBLint | EPUBCheck | epubveri |
| --- | ---: | ---: | ---: |
| Median time (ms) | 2.873 | 2330.535 | 6.768 |
| p95 time (ms) | 9.945 | 2695.899 | 14.578 |
| Median peak RSS (MiB) | 2.375 | 259.664 | 6.938 |
| p95 peak RSS (MiB) | 3.750 | 278.062 | 13.672 |
| Median CPU time (ms) | 1.849 | 5661.735 | 5.758 |
| p95 CPU time (ms) | 10.554 | 10443.089 | 13.296 |

### Native release history on the M2

We began timing EPUBCheck as a fresh process in 1.0. The M2 series below
retains the same two-tool method back to 0.3. Compare numbers within each
row. The Apple M1 and M2 measurements are separate experiments.

Each cell gives EPUBLint first and epubveri 0.58.0 second. We used an Apple M2 with 8 GB of RAM, a native Release build with link-time optimization and separately installed native Apple Silicon tools. Each CLI runs three times in a fresh process for each input. We use the median for each book before computing percentiles across the 732 books. CPU time includes user and system time. Peak memory is resident set size. Measurements include startup, validation and JSON output. Background activity affects these numbers, especially the slowest runs.

| Version | Median ms | p95 ms | Median peak MiB | p95 peak MiB | Median CPU ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 2.188 / 6.069 | 9.170 / 14.574 | 1.984 / 6.656 | 3.391 / 13.438 | 1.468 / 5.263 |
| 0.4.0 | 2.171 / 5.989 | 9.133 / 13.431 | 1.984 / 6.672 | 3.406 / 13.391 | 1.441 / 5.215 |
| 0.5.0 | 2.920 / 7.841 | 13.744 / 21.599 | 2.047 / 6.688 | 3.438 / 13.297 | 1.913 / 6.390 |
| 0.6.0 | 2.193 / 5.921 | 9.563 / 14.174 | 2.062 / 6.672 | 3.453 / 13.156 | 1.475 / 5.162 |
| 0.7.0 | 2.210 / 6.088 | 9.982 / 14.207 | 2.047 / 6.656 | 3.469 / 13.281 | 1.499 / 5.321 |
| 0.8.0 | 2.169 / 5.917 | 9.038 / 14.081 | 2.062 / 6.656 | 3.500 / 13.375 | 1.457 / 5.158 |
| 0.9.0 | 2.144 / 5.876 | 8.986 / 13.223 | 2.062 / 6.672 | 3.484 / 13.375 | 1.449 / 5.120 |
| 1.0.0 | 2.144 / 5.951 | 9.450 / 13.967 | 2.062 / 6.656 | 3.469 / 13.156 | 1.470 / 5.205 |

There was other CPU activity during the 0.5 run. Both tools had higher median and p95 times than in the 0.4 run. Compare the pair within a row. A change between rows alone is weak evidence of a regression or a speedup.

## Individual books and edits

The first three columns count books. The executable size is for the local arm64 CLI before stripping. The final columns measure the median of 101 alternating edits to one chapter of a generated 100-chapter book. The timer covers the C validation call on bytes already in memory. The session reuses the other 99 chapters, the shared stylesheet and the navigation document. We check each report against a fresh validation.

| Version | Faster than epubveri | Lower peak RSS than epubveri | Same verdict as epubveri | CLI bytes | Fresh ms | Reusing session ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 710 | 732 | 712 | 1082808 | 6.675 | 0.335 |
| 0.4.0 | 710 | 732 | 712 | 1102040 | 6.607 | 0.324 |
| 0.5.0 | 701 | 732 | 712 | 1161240 | 6.970 | 0.357 |
| 0.6.0 | 711 | 732 | 712 | 1187192 | 6.576 | 0.318 |
| 0.7.0 | 708 | 732 | 712 | 1208728 | 6.610 | 0.318 |
| 0.8.0 | 714 | 732 | 712 | 1208968 | 6.475 | 0.314 |
| 0.9.0 | 713 | 732 | 712 | 1225128 | 6.450 | 0.310 |
| 1.0.0 | 713 | 732 | 712 | 1225128 | 6.498 | 0.311 |

## Drafts in 0.5

In a separate run we tried the same one-chapter edit in three forms. The editor can skip creating an archive if it already has the buffers. With a folder, the time includes enumeration, opening and reading the files. We prepared both revisions before timing, alternated them 101 times on the M2 and compared every report with a fresh check. Each edit reused 101 resources. All times below are milliseconds.

| Input | Fresh median | Fresh p95 | Edit median | Edit p95 |
| --- | ---: | ---: | ---: | ---: |
| EPUB in memory | 6.604 | 6.850 | 0.320 | 0.352 |
| Named buffers | 5.877 | 6.387 | 0.371 | 0.457 |
| Draft folder | 11.038 | 13.926 | 5.315 | 7.125 |

We also tried 732 public fixtures. Python could read 728 as distinct named files. We compared two session calls with a fresh draft check for each one, with the accessibility option off and on. All 2,912 pairs matched, including the dependency lists.

In the default mode, 722 of 728 drafts got the same verdict as the original archives. Three ZIPs had the wrong first entry, two had invalid UTF-8 file names and one had an extra field in the mimetype header. An unpacker can discard or transform all of that information. **Check the exported EPUB too.** Exact message lists matched on 713 books and the dependency lists matched on 726. The archive check stopped early on the two with malformed names.

```sh
for mode in archive directory resources; do
  python3 tools/session_benchmark.py build/libepublint.dylib --mode "$mode"
done
python3 tools/check_drafts.py --library build/libepublint.dylib --paths "$work/public.paths"
python3 tools/check_drafts.py --library build/libepublint.dylib --paths "$work/public.paths" --accessibility
```

The 0.6 CLI measurements used the release candidate with 175 translated repair tips. The final build adds tips for 12 more diagnostic codes. This changes the executable size slightly. The validation rules are the same.

## Mac app in 0.6

On the generated 100-chapter book, the direct call took **7.05 ms** and the Mac app took **7.88 ms** through layout. Both medians cover 51 checks with the file already on disk. The app dispatches validation to a background queue and presents the result on the main thread. The [test harness](mac.md#inside-the-app) skips application launch, file selection and drawing to the display.

The AppKit test process had a physical footprint of 11.2 MiB with the initial window ready and 24.1 MiB after the checks. Peak RSS including shared framework pages was 74.2 MiB. These readings cover the whole test process. They measure a different workload from the CLI table.

We also compared the WebAssembly and native JSON reports on the same 732 publications, eight additional public-domain books and 168 synthetic cases. All 7,264 comparisons matched across the eight combinations of accessibility, source excerpts and dependency reporting.

## Reproduce a row

For three tools, follow the [1.0 instructions](results-1.0.md#repeat-the-comparison).
For the earlier two-tool method, use the steps below.

Check out the version tag. Follow the [source and build instructions](results.md#reproduce-the-measurements) for the exact EPUBCheck, W3C and IDPF revisions. Generate the paths and oracle output as shown there. Retain the original archives. Use this order to run the comparison on macOS. Replace the library suffix on Linux.

```sh
cat "$work/expanded.paths" "$work/archives.paths" "$work/w3c.paths" "$work/idpf.paths" > "$work/public.paths"
cat "$work/expanded.tsv" "$work/archives.tsv" "$work/w3c.tsv" "$work/idpf.tsv" > "$work/public.tsv"
python3 tools/compare.py --epublint build/epublint --paths "$work/public.paths" --oracle "$work/public.tsv"
python3 tools/check_modes.py --epublint build/epublint --library build/libepublint.dylib --jobs 1 --paths "$work/public.paths"
python3 tools/benchmark.py --epublint build/epublint --epubveri epubveri --paths "$work/public.paths" --rounds 3 --seed 2026 --require-win
python3 tools/session_benchmark.py build/libepublint.dylib
wc -c build/epublint
```

The speed test also checks median and p95 time and memory on the subset where the two tools agree on the verdict. A run fails its performance check if any of those eight comparisons misses the target. Different checks can lead to different amounts of work even when both tools give the same verdict.
