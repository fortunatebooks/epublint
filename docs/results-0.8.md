# Large chapters, damaged archives and stopped checks

A read-along book can put an ID on every word. A book with the same amount of prose and no IDs is much cheaper to check. We made a small [generator](../tools/measure_limits.py) to see how much each part costs.

## How much did it save?

We ran both versions on the same Apple M1 with 8 GB of RAM. Each cell is the median of seven runs. Both executables were built for Apple silicon with release optimizations and link-time optimization.

| Generated input | 0.7 ms | 0.8 ms | 0.7 peak MiB | 0.8 peak MiB |
| --- | ---: | ---: | ---: | ---: |
| Two-byte file | 1.73 | 1.85 | 1.91 | 1.89 |
| Missing package | 1.69 | 1.84 | 2.11 | 2.12 |
| Oversized container XML | 1.68 | 1.83 | 2.02 | 1.98 |
| XML nesting limit | 1.92 | 2.12 | 2.50 | 2.50 |
| 25,000 invalid paragraphs | 10.06 | 10.50 | 3.47 | 3.48 |
| 500 IDs | 1.99 | 2.10 | 2.42 | 2.41 |
| 50,000 IDs | 18.56 | 16.48 | 7.36 | 5.55 |
| 200,000 IDs | 68.59 | 59.42 | 21.58 | 13.69 |
| 100,000 links backward | 39.96 | 28.43 | 20.56 | 2.61 |
| 100,000 links forward | 38.59 | 31.25 | 20.56 | 9.16 |
| Record limit, backward links | 141.34 | 134.61 | 73.03 | 2.69 |
| Record limit, forward links | 141.84 | 137.96 | 73.03 | 29.11 |
| 4 MiB of prose | 11.05 | 11.15 | 6.42 | 2.62 |
| 32 MiB of prose | 82.14 | 74.88 | 2.73 | 2.80 |

The two link tests repeat the same target. In the first, all the links point back to an ID the reader has seen. In the second, that ID comes last. The record-limit examples use 500,001 links and are meant to stop early. The other records in the package count toward the same limit. A real book with lots of different long URLs can use more memory.

On a small input the time to launch the validator is a large part of the total. We saw some slightly slower runs on the smallest cases. The clearest differences were in the chapters with many IDs or links.

The 4 MiB chapter has almost nothing to index. It took 11.15 ms in 0.8 and 11.05 ms in 0.7. Peak memory fell from 6.42 MiB to 2.62 MiB. We were already streaming the 32 MiB chapter in 0.7. Here the new decoder saved 7.26 ms and used another 0.07 MiB.

## Where the memory goes

We used to keep a hash table of strings for the IDs in each chapter. A short name like `m42` could take much more space in the table than it took on the page. Now we put the characters together and keep an offset, the element's position in reading order, a hash and a link to the next candidate. We still compare the actual characters on lookup. Two IDs on the same element have the same reading position.

The location of an ID matters if another element in that chapter uses the same ID. Once the chapter closes, no other chapter can cause that particular error. We can give back the line and column data and keep just the index.

A link to a section at the top of the current chapter is another opportunity to give memory back early. If the ID already exists and the link is a simple fragment, we can finish that check while reading the paragraph. A link to a later section has to wait. We keep the URL and optional type together and store offsets into that text. Both kinds of link count toward the work limit. Moving the target above the link cannot get a book past the limit.

We [stream compressed XML over 1 MiB](validation.md#large-xml-documents). A chapter with a lot of repeated text can fit in a few kilobytes on disk. That lets the bundled decoder read the entire compressed input at once and pass the text to Expat through a small sliding window. We use zlib for larger inputs. We tested both paths with edits to an ID containing a Japanese character, including a case that splits the character across two input blocks.

## What happens when a check stops

* A damaged ZIP directory can prevent us from finding any content at all. We check both the classic and ZIP64 directory fields when both are present. An ordinary ZIP with exactly 65,535 entries is a special case. That number also serves as a ZIP64 marker. We check where the directory ends before looking for a ZIP64 record.
* If the container XML breaks after a rootfile declaration, we discard that partial list. We can't tell which renditions it was supposed to contain.
* A `LINT-001` means EPUBLint reached a [processing limit](validation.md#processing-limits). That can happen in a well-formed book. We report the resource and position when available. We keep the reason for stopping even if the report has already filled its 1,000 detail slots.
* The detail limit by itself doesn't stop validation. The test with 25,000 invalid paragraphs expects the full error count and 1,000 details, with `checker.messagesTruncated` set.
* We check whether a cached chapter still fits in the remaining budget. If an earlier edit took up more space, we read the chapter again to find the same stopping point as a fresh check. A stopped check clears the session cache.

## A video compressed twice

One [Readium test](results-0.7.md#a-second-set-of-publications) was slower than the others. We unpacked it, stored its MP4 without a second layer of compression and checked that every file inside still had the same bytes. In a separate run of 15 shuffled trials on our M2, EPUBLint took a median of 13.29 ms on the original, 13.36 ms when we repacked it with Deflate and 5.31 ms when we stored the video uncompressed. The second layer of compression had saved about 135 KB on a 9.1 MB file.

In a Deflate stream containing already-compressed media, many individual bytes can have Huffman codes exactly eight bits long. In that case we can look up four codes in parallel. We try this only when the stream saved about ten percent or less. The compression ratio is a hint. The decoder has to confirm that **each** code gives one literal byte and uses exactly eight bits before advancing. If any lookup fails that test, we let the usual decoder handle the same input.

The [window tests](../tests/window.cpp) exercise the decoder directly, including a bad checksum, a short input, extra bytes and changes in code length. We still check the compressed length, the number of bytes produced and the CRC of the whole resource.

On the [47 extra DAISY and Readium publications](results-0.7.md#a-second-set-of-publications), EPUBLint 0.8.0 finished faster and used less peak memory on **all 47**. Here are the results from three fresh processes per book and tool on the M2. Both validators agreed on 44 verdicts. For the Readium video that took longer in 0.7, both reported the same two issues.

<details>
<summary>Original 0.8 measurements on the M2</summary>

| Test | EPUBLint median ms | epubveri 0.58.0 median ms | EPUBLint median peak MiB | epubveri median peak MiB |
| --- | ---: | ---: | ---: | ---: |
| 47 publications | 2.59 | 13.38 | 2.30 | 8.86 |
| Readium video alone | 13.78 | 17.00 | 3.94 | 18.30 |

</details>

**Three-way comparison added with 1.0.** We [repeated the checks](results-1.0.md) on an Apple M1 with a fresh process per tool and book. Two Readium tests include a video of 9,131,982 bytes. Row 777 corresponds to the case above.

| Inputs | Median | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: | ---: |
| 47 DAISY and Readium | time (ms) | 3.70 | 2,453.73 | 14.61 |
| 47 DAISY and Readium | peak RSS (MiB) | 2.59 | 266.16 | 9.27 |
| Readium video (row 777) | time (ms) | 15.51 | 2,894.21 | 20.13 |
| Readium video (row 777) | peak RSS (MiB) | 4.22 | 295.75 | 18.67 |

## Where we took longer

We used a 0.8 release candidate to select examples for a closer look. Across 732 public inputs it used less peak memory on every input and took less time on 710. Four of the other 22 were small rejected publications. The difference there was under 0.2 ms. The remaining 18 were W3C tests with large media files. Several of them share the same recording.

We made a copy of each of the 18 tests. In each copy we flipped the same bit in both ZIP checksums for the largest file. The two headers still agreed, but the checksums no longer matched the bytes. Python's ZIP reader confirmed this on every copy.

| Validator | Originals accepted | Copies rejected |
| --- | ---: | ---: |
| EPUBLint 0.8.0 | 18 / 18 | 18 / 18 |
| EPUBCheck 5.4.0 | 18 / 18 | 0 / 18 |
| epubveri 0.58.0 | 18 / 18 | 0 / 18 |

EPUBLint reported `PKG-004` on each copy. Verifying the whole stream costs time. This experiment shows a difference in what the default checks catch. It doesn't tell us how much of the timing gap that difference explains. The 18 altered copies are outside the benchmark and the agreement tables.

After one more check for truncated streams, we repeated the [full benchmark](release-results.md). This time EPUBLint finished faster on 714 of the 732 inputs and used less peak memory on all 732. Sixteen of the 18 slower cases contained an MP3 or MP4. The other two were small books both validators rejected.

## Comparing the two readers

We built a second copy of EPUBLint with `-DEPUBLINT_WINDOWED_INFLATE=OFF`. This uses the regular archive reader for both XML and media. We compared both builds on the 732 original public inputs and 47 extra publications. Each ran with all eight combinations of excerpts, accessibility and dependency reporting. All **6,232** pairs of JSON reports matched byte for byte.

We repeated the [cross-platform check from 0.7](results-0.7.md#comparing-platforms-and-speed) with all 955 inputs. Windows and macOS agreed on all 7,640 reports, ignoring the line ending. The browser build produced the same JSON values on all 7,640 as well.

One generated test puts two problems in the same chapter. The last part contains an unusually long link, and there is a stray byte after the compressed stream. The order matters. Both readers check the end of the stream before passing the last block to the XML parser. That test now reports the broken archive first.

## Reproduce the tests

Build the two tags in separate directories with the [same compiler options](results.md#reproduce-the-measurements). The measurement tool works on macOS and Linux. It creates the books in a temporary directory, checks each result before timing it and reports medians from seven fresh processes. It randomizes which executable runs first using a fixed seed. Leave off `--previous` to test just one build.

```sh
ctest --test-dir build --output-on-failure
python3 tools/measure_limits.py --epublint build/epublint --previous "$previous/epublint"
```

For the public books, use the [original 732 inputs](release-results.md#reproduce-a-row) and the [47 extra publications](results-0.7.md#reproduce-a-comparison). The time measurements include process startup and JSON output. The memory figures are peak resident set size for each tool. They exclude the program that creates the books.

To repeat the checksum experiment, use the `w3c.paths` list from the original build. The [generator](../tools/media_cases.py) keeps the originals intact and writes 18 copies to a new directory. Keep them local. The output list alternates each original with its copy, so even-numbered rows are the altered ones.

```sh
python3 tools/media_cases.py "$work/w3c.paths" "$work/checksums" > "$work/checksums.paths"
java -Xmx384m -XX:ActiveProcessorCount=1 -XX:+UseSerialGC \
  -Djava.awt.headless=true -Djavax.xml.accessExternalDTD= \
  -Djavax.xml.accessExternalSchema= -cp "build/oracle:$JAR" Oracle \
  < "$work/checksums.paths" > "$work/checksums.tsv"
python3 tools/compare.py --epublint build/epublint --epubveri epubveri \
  --paths "$work/checksums.paths" --oracle "$work/checksums.tsv" --differences
```
