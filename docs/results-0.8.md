# Large chapters, damaged archives and stopped checks

A read-along book can put an ID on every word. A book with the same amount of prose and no IDs is much cheaper to check. We made a small [generator](../tools/measure_limits.py) to see how much each part costs.

## How much did it save?

We ran both versions on the same Apple M1 with 8 GB of RAM. Each cell is the median of seven runs. Both executables were built for Apple silicon with release optimizations and link-time optimization.

| Generated input | 0.7 ms | 0.8 ms | 0.7 peak MiB | 0.8 peak MiB |
| --- | ---: | ---: | ---: | ---: |
| Two-byte file | 1.75 | 1.86 | 1.91 | 1.91 |
| Missing package | 1.71 | 1.85 | 2.11 | 2.12 |
| Oversized container XML | 1.69 | 1.84 | 2.02 | 2.02 |
| XML nesting limit | 1.91 | 2.10 | 2.50 | 2.50 |
| 25,000 invalid paragraphs | 10.04 | 10.24 | 3.47 | 3.48 |
| 500 IDs | 1.95 | 2.07 | 2.42 | 2.42 |
| 50,000 IDs | 17.38 | 16.12 | 7.36 | 5.72 |
| 200,000 IDs | 66.43 | 59.06 | 21.58 | 13.69 |
| 100,000 links backward | 38.28 | 28.02 | 20.56 | 2.55 |
| 100,000 links forward | 38.49 | 31.75 | 20.56 | 9.22 |
| Record limit, backward links | 142.72 | 130.48 | 73.03 | 2.66 |
| Record limit, forward links | 143.86 | 143.07 | 73.03 | 29.17 |
| 4 MiB of prose | 11.11 | 12.18 | 6.42 | 2.59 |
| 32 MiB of prose | 82.32 | 82.89 | 2.73 | 2.73 |

The two link tests repeat the same target. In the first, all the links point back to an ID the reader has seen. In the second, that ID comes last. The record-limit examples use 500,001 links and are meant to stop early. The other records in the package count toward the same limit. A real book with lots of different long URLs can use more memory.

On a small input the time to launch the validator is a large part of the total. We saw some slightly slower runs on the smallest cases. The clearest differences were in the chapters with many IDs or links.

The 4 MiB chapter is a useful counterexample. This is plain, repetitive text with almost nothing to index. Streaming used 2.59 MiB of memory instead of 6.42 MiB and took about one millisecond longer. The 32 MiB chapter already used the streaming reader in 0.7.

## Where the memory goes

We used to keep a hash table of strings for the IDs in each chapter. A short name like `m42` could take much more space in the table than it took on the page. Now we put the characters together and keep an offset, the element's position in reading order, a hash and a link to the next candidate. We still compare the actual characters on lookup. Two IDs on the same element have the same reading position.

The location of an ID matters if another element in that chapter uses the same ID. Once the chapter closes, no other chapter can cause that particular error. We can give back the line and column data and keep just the index.

A link to a section at the top of the current chapter is another opportunity to give memory back early. If the ID already exists and the link is a simple fragment, we can finish that check while reading the paragraph. A link to a later section has to wait. We keep the URL and optional type together and store offsets into that text. Both kinds of link count toward the work limit. Moving the target above the link cannot get a book past the limit.

For compressed XML larger than 1 MiB we send 64 KiB blocks to the XML parser. A test splits a Japanese character in an ID between two blocks, then changes the ID and changes it back in an editing session.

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
