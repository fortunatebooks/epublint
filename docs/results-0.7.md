# What we learned from the books that disagreed

We started with a single disagreement about whether a book passed. Then we looked at every input where the checkers returned different numbers of errors or warnings. That second pass turned out to be just as useful.

## The stylesheet with a bad byte

In one of the IDPF samples a stylesheet has a comment that isn't valid UTF-8. The first bad byte is at line 2, column 41. EPUBCheck 5.4.0 accepts that book. EPUBLint rejects it with `CSS-004`. [EPUB 3.3 requires UTF-8 or UTF-16](https://www.w3.org/TR/epub-33/#confreq-css-encoding) throughout a stylesheet, including comments. We kept the error.

Before 0.7 we pointed to the start of the file. Now we count lines and Unicode characters up to the error. That extra scan only runs on malformed input. We also check for a trailing half-character or unpaired surrogate in UTF-16 stylesheets. Inline CSS has already gone through the XML decoder and can skip this part.

## The same verdict can hide a different problem

In one book, both validators reported two `RSC-005` errors. Our two errors both described the same malformed metadata reference. EPUBCheck found that reference and a bad `type` attribute on a style element. We removed the second message about the reference and added the style check. The count stayed the same.

A duplicate ID is a different case. An editor needs both locations to decide which reference to change. We now report the first use once and point to each repeat. While we read the chapter, we keep the first location of each ID. When the chapter closes, we keep just the ID and its reading order.

We also fixed three problems that show up in less common kinds of books.

* A dictionary check could apply to an ordinary article that happened to follow the dictionary. It now checks the direct entries of the [dictionary section](https://idpf.org/epub/dict/). A definition in a condensed entry alone is insufficient.
* A [region navigation](https://idpf.org/epub/renditions/region-nav/) link can point to a single area of a page or form part of a pair across a spread. We check each list item and report where its structure breaks.
* An EPUB can declare the [SVG property](https://www.w3.org/TR/epub-33/#svg) for an SVG embedded by reference through an object, an iframe, a video poster or a background in inline CSS. We used to call that property unused.

For read-along books, `MED_016` warns when the total duration differs from the sum of the individual media overlay durations by [more than one second](https://www.w3.org/TR/epub-33/#total-duration). A difference of exactly one second is fine. If an individual time is missing or malformed, fix that first.

## Which version is the book?

The same fragment can pass in one book and fail in another. These examples use the appropriate package and navigation files for each version. “Pass” means EPUBLint found no error in that example. The [test cases](../tests/versions.py) also include controls with ordinary paragraphs, abbreviations and table cells.

| Change | EPUB 2 | EPUB 3 |
| --- | --- | --- |
| Put `colspan` on a paragraph | Fail | Fail |
| Put `colspan` on a table cell | Pass | Pass |
| Omit `type` on an XHTML `style` element | Fail | Pass |
| Put a `param` inside an `object` | Pass | Fail |
| Use `acronym` | Pass | Fail |
| Add a `section` around a heading | Fail | Pass |
| Include an empty `dc:subject` | Pass | Fail |

EPUBCheck 5.4.0 and EPUBLint agreed on all 24 verdicts and the sets of diagnostic IDs and severities. They rejected ten of the examples. The counts agreed in 23 cases. For the EPUB 2 example with a `section`, EPUBCheck reported one more `RSC-005`.

The [HTML rules for obsolete features](https://html.spec.whatwg.org/multipage/obsolete.html) help explain the difference for `param` and `acronym`. Use `abbr` for an abbreviation in either version.

## The original 732 inputs

Each row counts books. The last two columns compare errors, fatal errors and warnings. The first of these columns compares the set of pairs of severity and ID. The last also compares the number of occurrences of each pair. Neither checks the explanation or location.

| Source | Books | EPUBCheck rejected | Same verdict | Same IDs and severities | Same counts too |
| --- | ---: | ---: | ---: | ---: | ---: |
| EPUBCheck expanded | 454 | 222 | 454 | 442 | 440 |
| EPUBCheck original archives | 24 | 14 | 24 | 24 | 24 |
| W3C EPUB tests | 209 | 30 | 209 | 206 | 204 |
| IDPF samples | 45 | 4 | 44 | 42 | 41 |
| **Total** | **732** | **270** | **731** | **714** | **709** |

All 2,196 comparisons between the CLI, library and repeated session reports matched. See the [release measurements](release-results.md) for the timing and memory results.

One region navigation test illustrates why the last two columns differ. A list item contains only plain text. We flag the text and point out that the item needs a link or a pair of links. A similar problem occurs in a span. Both checkers reject the document with `RSC-005`. We give two more messages overall.

Some differences remain by design. We flag unrecognized media headers and tell you when we can't inspect encrypted content. We don't implement the old Open eBook package format. For an unsupported external entity declaration, we stop parsing that document immediately and continue with other resources. The checkers also differ on how many follow-up errors to report after an invalid URL.

## A second set of publications

We added three public projects to get more examples of fixed layout, audio, older markup and accessibility. Eleven of the 45 Readium archives are byte-for-byte repeats of other files in that repository. We counted each distinct archive once. These are tests of reading systems or examples of publishing workflows. Some were written for older versions of the specification. This table measures agreement with EPUBCheck on the files as they stand. It says nothing about how well a reading system performs.

| Source | Books | EPUBCheck rejected | Same verdict | Same IDs and severities | Same counts too |
| --- | ---: | ---: | ---: | ---: | ---: |
| [DAISY accessibility tests](https://github.com/daisy/epub-accessibility-tests/tree/72c4c4f1977eff0f5c360faa16f276dbce8d2525/content) | 12 | 3 | 12 | 12 | 11 |
| [DAISY Pipeline samples](https://github.com/daisy/pipeline-samples/tree/10bbb8e2e60bcb11eb8d96a17c96f62d39fb64be) | 1 | 1 | 1 | 1 | 1 |
| [Readium test files](https://github.com/readium/readium-test-files/tree/743a3c973168e67be791787fe1c2b917ea98e56d) | 34 | 32 | 34 | 31 | 13 |
| **Total** | **47** | **36** | **47** | **44** | **25** |

Version 0.6 already agreed on every verdict in this set. It matched IDs and severities on 42 books and counts on 15. In 0.7 the three remaining ID differences are media header warnings. Another 19 books differ in counts. Seventeen have a placeholder in a `time` element and two have an impossible month in a modification timestamp.

We also repeated the [eight Project Gutenberg checks](results-0.2.md). Both validators rejected all eight and agreed on the counts by ID and severity. These books share an export template.

## Comparing platforms and speed

**Three-way comparison added with 1.0.** We repeated the 47-book comparison on an Apple M1 with all three tools, including a fresh JVM for each EPUBCheck run. These are [new measurements](results-1.0.md). The original 0.7 experiment below ran on an M2 and timed the two native commands.

| Inputs | Median | EPUBLint 1.0.0 | EPUBCheck 5.4.0 | epubveri 0.58.0 |
| --- | ---: | ---: | ---: | ---: |
| 47 DAISY and Readium | time (ms) | 3.70 | 2,453.73 | 14.61 |
| 47 DAISY and Readium | peak RSS (MiB) | 2.59 | 266.16 | 9.27 |
| Readium video (row 777) | time (ms) | 15.51 | 2,894.21 | 20.13 |
| Readium video (row 777) | peak RSS (MiB) | 4.22 | 295.75 | 18.67 |

On a Mac with an M2 and 8 GB of memory, EPUBLint 0.7.0 had a median time of **2.73 ms** on the 47 extra books. The median for epubveri 0.58.0 was **13.74 ms**. Median peak RSS was **2.31 MiB** and **8.84 MiB**, respectively. We timed three fresh processes per book and tool, including JSON output. The two tools agreed on 44 verdicts. EPUBLint used less peak memory on all 47 and finished faster on 46. The exception contained a roughly 9 MB video compressed again inside the ZIP.

We also checked that readers get the same report on different computers. We took the 732 original inputs, 47 extra publications, eight Gutenberg books and 168 generated cases. We ran each of those 955 inputs with all eight combinations of excerpts, accessibility checks and dependency reporting. All **7,640** Windows x64 reports matched the Mac reports byte for byte, excluding the line ending. We compared the parsed JSON from the WebAssembly build against the Mac reports as well. All 7,640 matched.

The first run found a difference on a book with missing encrypted resources. Windows and macOS reported the same problems in a different order. We now sort the missing paths before reporting them.

## Reproduce a comparison

Follow the [build and reference instructions](results.md#reproduce-the-measurements) for the original inputs and EPUBCheck 5.4.0. For the second set, use clean checkouts of the three revisions linked above. Point the variables below at their roots. Keep the work directory separate.

```sh
python3 tools/additional_samples.py "$DAISY_TESTS" "$DAISY_PIPELINE" "$READIUM_TESTS" \
  "$work/extra" > "$work/extra.paths"
java -Xmx384m -XX:ActiveProcessorCount=1 -XX:+UseSerialGC \
  -Djava.awt.headless=true -Djavax.xml.accessExternalDTD= \
  -Djavax.xml.accessExternalSchema= -cp "build/oracle:$JAR" Oracle \
  < "$work/extra.paths" > "$work/extra.tsv"
python3 tools/compare.py --epublint build/epublint --paths "$work/extra.paths" \
  --oracle "$work/extra.tsv" --differences
python3 tools/benchmark.py --epublint build/epublint --epubveri epubveri \
  --paths "$work/extra.paths" --rounds 3 --seed 2026 --require-win
```

For the 24 small version examples, run `python3 tests/versions.py "$work/pairs" > "$work/pairs.paths"` and repeat the last two commands with `pairs.paths` and `pairs.tsv`.

The [comparison tool](../tools/compare.py) reports the input number starting at 1. A difference at input 12 corresponds to line 12 of the paths file. The output includes the two verdicts and any missing or extra diagnostic counts. When a report hits the message limit, the tool compares verdicts and marks that row as truncated. It leaves out the unreliable count differences.

For an unpublished book, keep the list of paths, the full reports and any excerpts to yourself. To report a discrepancy, share the diagnostic codes and a few lines of invented markup that reproduce it. The [test generator](../tests/books.py) makes small EPUB 2 and EPUB 3 books for this purpose.
