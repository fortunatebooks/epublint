# What changed in EPUBLint 0.2

A test for `<p colspan="3">` tells us whether we caught one mistake. It doesn't tell us whether we broke a perfectly good table along the way. For 0.2 we started making [pairs of tiny books](../tests/mutations.py). One has valid markup. The other changes one thing.

On 18 December 2026 we ran the same 84 pairs through 0.1.0, [0.2.0](https://github.com/fortunatebooks/epublint/commit/2f498d23094a312af95aae57c9857f7a23259942) and EPUBCheck 5.4.0. All three accepted all 84 controls.

| Validator | Defective examples rejected | Missed |
| --- | ---: | ---: |
| EPUBLint 0.1.0 | 47 | 37 |
| EPUBLint 0.2.0 | 84 | 0 |
| EPUBCheck 5.4.0 | 83 | 1 |

We chose these cases while developing the checks. They include repeated variations of the same rule, so the numbers don't predict how often we'll catch a mistake in a real book.

The one verdict difference is an EPUB 2 cell with `colspan="two"`. EPUBCheck accepts it. We keep the numeric check because a reading system needs a column count. We also keep a version difference in definition lists. EPUB 2 allows a description without a preceding term. EPUB 3 requires the term.

Both tools reported the same set of diagnostic IDs and severities on 167 of the 168 inputs. The number of findings per ID and severity matched on 159. For example, a single malformed element can trigger a second error about its parent.

## Public regression tests

We reused the [pinned sources and packaging procedure](results.md#reproduce-the-measurements) from 0.1. A verdict records whether a book has any errors or fatal findings. The last two columns also include warnings. They ignore wording, location and order.

| Inputs | Books | Same verdict as EPUBCheck | Same IDs and severities | Same counts too |
| --- | ---: | ---: | ---: | ---: |
| EPUBCheck expanded fixtures | 454 | 454 | 442 | 432 |
| EPUBCheck original archives | 24 | 24 | 24 | 24 |
| W3C EPUB tests | 209 | 209 | 205 | 203 |
| IDPF EPUB 3 samples | 45 | 44 | 42 | 41 |
| **Total** | **732** | **731** | **713** | **700** |

Two reports now agree more closely with EPUBCheck. When two manifest URLs pointed outside the book, 0.1 treated the unresolved paths as identical remote resources. We now report the two bad URLs and skip the spurious duplicates and locality errors. In another book a forbidden file URL led to a misleading warning about an unused remote resource declaration. We keep the URL error and suppress that warning when we can't resolve the resource.

The remaining verdict difference is the same IDPF stylesheet as in 0.1. A comment contains invalid UTF-8. We check the encoding of the whole stylesheet, including comments. The [regression test](../tests/test.py) uses a single synthetic bad byte.

## A separate check on eight books

We set aside eight [Project Gutenberg](https://www.gutenberg.org/) EPUB 3 downloads with images for the final comparison (IDs 11, 84, 1342, 1661, 2701, 345, 2600 and 174). Both EPUBLint versions and EPUBCheck rejected all eight with matching counts of `RSC-005`. All eight shared a navigation markup issue involving `aria-label`. One book had two occurrences. This is a particularly narrow sample because the books share an export template. The downloads can change over time.

epubveri 0.58.0 accepted all eight. Our benchmark requires a comparison on books where both tools give the same verdict. There were none in this group, so it failed that requirement. We left these books out of the performance table.

## Speed and memory

**Three-way comparison added with 1.0.** We repeated the public test groups on an Apple M1 with all three tools, including a fresh JVM for each EPUBCheck run. These are [new measurements](results-1.0.md). The original 0.2 experiment below ran on an M2 and timed the two native commands.

| Inputs | Median | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: | ---: |
| 687 EPUBCheck and W3C | time (ms) | 2.85 | 2,322.29 | 6.68 |
| 687 EPUBCheck and W3C | peak RSS (MiB) | 2.36 | 258.55 | 6.92 |
| 45 IDPF | time (ms) | 8.16 | 2,636.23 | 17.84 |
| 45 IDPF | peak RSS (MiB) | 3.55 | 270.42 | 10.88 |

<details>
<summary>Original 0.2 measurements, including the 95th percentiles</summary>

We used an Apple M2 with 8 GB of RAM, a Release build with link-time optimization and the native Apple Silicon build of epubveri 0.58.0. Each tool ran in a fresh process three times per book. We took each book's median and then calculated the median and 95th percentile across books. Peak memory is resident set size. Each cell gives EPUBLint first and epubveri second.

| Inputs | Median ms | p95 ms | Median peak MiB | p95 peak MiB |
| --- | ---: | ---: | ---: | ---: |
| 687 EPUBCheck and W3C inputs | 2.294 / 6.423 | 4.211 / 9.950 | 1.969 / 6.656 | 2.531 / 8.094 |
| 667 of those with matching verdicts | 2.292 / 6.420 | 4.211 / 9.950 | 1.969 / 6.656 | 2.531 / 8.094 |
| 45 IDPF samples, all with matching verdicts | 7.433 / 16.773 | 63.083 / 349.206 | 3.172 / 10.484 | 4.547 / 39.094 |

EPUBLint took less time on 668 of 687 test inputs and 44 of 45 samples. It used less peak memory on all 732. The two tools implement different checks. These timings include startup and JSON output and can vary with system load.

Across all 908 inputs, the CLI matched 2,724 library reports from [three validation modes](../tools/check_modes.py). We also ran the WebAssembly engine extracted from the offline download in Node.js. All 908 parsed JSON reports matched the native CLI.

</details>

## Repeat the comparison

Follow the [setup instructions](results.md#reproduce-the-measurements) with the 0.2 source. Use the same Java harness for the pairs. The output directory should be empty.

```sh
mkdir "$work/pairs"
python3 tests/mutations.py --export "$work/pairs" > "$work/pairs.paths"
java -Xmx384m -XX:ActiveProcessorCount=1 -XX:+UseSerialGC \
    -Djava.awt.headless=true -Djavax.xml.accessExternalDTD= \
    -Djavax.xml.accessExternalSchema= -cp "build/oracle:$JAR" Oracle \
    < "$work/pairs.paths" > "$work/pairs.tsv"
python3 tools/compare.py --epublint build/epublint \
    --oracle "$work/pairs.tsv" --paths "$work/pairs.paths"
cat "$work/expanded.paths" "$work/archives.paths" "$work/w3c.paths" > "$work/checks.paths"
for group in checks idpf; do
    python3 tools/benchmark.py --epublint build/epublint --epubveri epubveri \
        --paths "$work/$group.paths" --rounds 3 --seed 2026 --require-win
done
```

The ordinary CTest suite runs the paired tests locally without Java. It checks the expected error ID on every defective book and requires every control to pass.
