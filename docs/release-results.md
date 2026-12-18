# Release measurements

The [0.1](results.md) and [0.2](results-0.2.md) reports describe the original experiments. From 0.3 onward we use a single list of 732 public inputs so each release has the same test. This page uses no private books.

## Agreement with EPUBCheck 5.4.0

We compare the default check, with optional audits off. An error or fatal finding rejects the book. The last two counts show where verdicts differ. A disagreement warrants investigation. Neither tool is a complete account of the standard.

| Version | Same verdict | Same IDs and severities | Same counts too | Only EPUBCheck rejected | Only EPUBLint rejected |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 731 | 713 | 700 | 0 | 1 |
| 0.4.0 | 731 | 713 | 700 | 0 | 1 |

## Command line

Each cell gives EPUBLint first and epubveri 0.58.0 second. We used an Apple M2 with 8 GB of RAM, a native Release build with link-time optimization and separately installed native Apple Silicon tools. Each CLI runs three times in a fresh process for each input. We use the median for each book before computing percentiles across the 732 books. CPU time includes user and system time. Peak memory is resident set size. Measurements include startup, validation and JSON output. Background activity affects these numbers, especially the slowest runs.

| Version | Median ms | p95 ms | Median peak MiB | p95 peak MiB | Median CPU ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 2.188 / 6.069 | 9.170 / 14.574 | 1.984 / 6.656 | 3.391 / 13.438 | 1.468 / 5.263 |
| 0.4.0 | 2.171 / 5.989 | 9.133 / 13.431 | 1.984 / 6.672 | 3.406 / 13.391 | 1.441 / 5.215 |

## Individual books and edits

The first three columns count books. The executable size is for the local arm64 CLI before stripping. The final columns measure the median of 101 alternating edits to one chapter of a generated 100-chapter book. The timer covers the C validation call on bytes already in memory. The session reuses the other 99 chapters, the shared stylesheet and the navigation document. We check each report against a fresh validation.

| Version | Faster | Lower peak RSS | Same verdict as epubveri | CLI bytes | Fresh ms | Reusing session ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 710 | 732 | 712 | 1082808 | 6.675 | 0.335 |
| 0.4.0 | 710 | 732 | 712 | 1102040 | 6.607 | 0.324 |

## Reproduce a row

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
