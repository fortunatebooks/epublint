# Large chapters, damaged archives and stopped checks

A read-along book can put an ID on every word. A book with the same amount of prose and no IDs is much cheaper to check. We made a small [generator](../tools/measure_limits.py) to see how much each part costs.

## How much did it save?

We ran both versions on the same Apple M1 with 8 GB of RAM. Each cell is the median of seven runs. Both executables were built for Apple silicon with release optimizations and link-time optimization.

| Generated input | 0.7 ms | 0.8 ms | 0.7 peak MiB | 0.8 peak MiB |
| --- | ---: | ---: | ---: | ---: |
| Two-byte file | 1.72 | 1.87 | 1.91 | 1.89 |
| Missing package | 1.70 | 1.84 | 2.11 | 2.12 |
| Oversized container XML | 1.69 | 1.84 | 2.02 | 1.98 |
| XML nesting limit | 1.89 | 2.10 | 2.50 | 2.50 |
| 25,000 invalid paragraphs | 10.06 | 10.09 | 3.47 | 3.48 |
| 500 IDs | 1.93 | 2.05 | 2.42 | 2.39 |
| 50,000 IDs | 17.46 | 15.53 | 7.36 | 5.53 |
| 200,000 IDs | 66.29 | 58.61 | 21.58 | 13.66 |
| 100,000 links backward | 38.27 | 27.31 | 20.56 | 2.59 |
| 100,000 links forward | 38.58 | 31.14 | 20.56 | 9.14 |
| Record limit, backward links | 142.07 | 126.78 | 73.03 | 2.69 |
| Record limit, forward links | 143.01 | 138.11 | 73.03 | 29.11 |
| 4 MiB of prose | 11.06 | 11.14 | 6.42 | 2.61 |
| 32 MiB of prose | 82.10 | 74.75 | 2.73 | 2.78 |

The two link tests repeat the same target. In the first, all the links point back to an ID the reader has seen. In the second, that ID comes last. The record-limit examples use 500,001 links and are meant to stop early. The other records in the package count toward the same limit. A real book with lots of different long URLs can use more memory.

On a small input the time to launch the validator is a large part of the total. We saw some slightly slower runs on the smallest cases. The clearest differences were in the chapters with many IDs or links.

The 4 MiB chapter has almost nothing to index. Peak memory fell from 6.42 to 2.61 MiB at a cost of 0.08 ms in this run. We were already streaming the 32 MiB chapter in 0.7. Here the new decoder saved 7.35 ms and used another 0.05 MiB.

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

One [Readium test](results-0.7.md#a-second-set-of-publications) was slower than the others. We unpacked it, stored its MP4 without a second layer of compression and checked that every file inside still had the same bytes. Most of the extra time disappeared.

In a Deflate stream containing already-compressed media, many individual bytes can have Huffman codes exactly eight bits long. In that case we can look up four codes in parallel. We try this only when the stream saved about ten percent or less. The compression ratio is a hint. The decoder has to confirm that **each** code gives one literal byte and uses exactly eight bits before advancing. If any lookup fails that test, we let the usual decoder handle the same input.

The [window tests](../tests/window.cpp) exercise the decoder directly, including a bad checksum, a short input, extra bytes and changes in code length. We still check the compressed length, the number of bytes produced and the CRC of the whole resource.

## Reproduce the tests

Build the two tags in separate directories with the [same compiler options](results.md#reproduce-the-measurements). The measurement tool works on macOS and Linux. It creates the books in a temporary directory, checks each result before timing it and reports medians from seven fresh processes. It randomizes which executable runs first using a fixed seed. Leave off `--previous` to test just one build.

```sh
ctest --test-dir build --output-on-failure
python3 tools/measure_limits.py --epublint build/epublint --previous "$previous/epublint"
```

For the public books, use the [original 732 inputs](release-results.md#reproduce-a-row) and the [47 extra publications](results-0.7.md#reproduce-a-comparison). The time measurements include process startup and JSON output. The memory figures are peak resident set size for each tool. They exclude the program that creates the books.
