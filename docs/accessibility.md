# Accessibility checks during editing

A missing image description and a misleading description are very different problems. EPUBLint can spot the first one in the markup. Someone who knows the book has to judge the second.

Select **Include accessibility checks** before opening a book in the [offline app](downloads.md). In a terminal, run the following command.

```sh
epublint --accessibility draft.epub
```

The ordinary checks still run. **Errors** affect the exit status. **Warnings** flag likely problems and recommendations. **Review** asks for a human decision. A review card can refer to a whole document, with the first relevant image as a starting point. A clean result doesn't certify accessibility.

## What we look for

| IDs | Questions |
| --- | --- |
| A11Y-001 to 003 | Does an XHTML image have an alternative? Are the descriptions useful in context? Are decorative images safe to skip? |
| A11Y-004 and 005 | Does the document declare its language? For EPUB 3, are both `lang` and `xml:lang` present? |
| A11Y-006, 007 and 016 | Does the heading outline skip levels within a document? Is a heading empty? Does an explicit heading role have a level? |
| A11Y-008 and 017 | Does a table containing data have any marked headers? Is an empty header intentional? Nested and presentation tables are handled separately. |
| A11Y-009 | Is an equivalent description available for meaningful SVG graphics? |
| A11Y-010 to 014 | Are the three required and two recommended discoverability properties present? |
| A11Y-015, 018 and 021 | Are there multiple main landmarks? Would a landmarks section help? Does the table of contents have a digital publishing role? |
| A11Y-019 | Do aria-activedescendant, aria-details or aria-errormessage list several IDs under [WAI-ARIA 1.2](https://www.w3.org/TR/wai-aria-1.2/)? Ordinary XHTML checks already report unresolved local references as RSC-005. The audit also checks ID references on SVG elements. |
| A11Y-020 | Is the language of the package metadata specified in EPUB 3? It can differ from the language of the publication. |

We look at the package and the same stream of XML events as the ordinary checks. An audit keeps a small stack while reading each document. It never builds a page layout or stores paragraphs. The check for an image alternative considers markup such as `alt`, ARIA labels and titles. We check the existence of referenced IDs but do not compute the full accessible name. For example, an existing label element might have no useful text. An [empty alt attribute](https://www.w3.org/WAI/WCAG22/Techniques/html/H67) asks a different question from an absent attribute. We skip markup hidden by an ancestor's `hidden` or `aria-hidden="true"` when checking exposed content. CSS can change what a reader actually sees.

For [EPUB Accessibility 1.1 discoverability](https://www.w3.org/TR/epub-a11y-11/#sec-disc-package), we check for non-empty `schema:accessMode`, `schema:accessibilityFeature` and `schema:accessibilityHazard` values. We recommend `schema:accessibilitySummary` and `schema:accessModeSufficient`. We read EPUB 3 package properties and EPUB 2 `meta` name/content pairs. We check presence only. Never copy feature or hazard claims from another book without reviewing them.

## What still needs attention

Check the reading order and listen to the book with assistive technology. Verify language changes, complex table associations, captions, extended descriptions, keyboard use, zoom and contrast. Try [Ace by DAISY](https://daisy.github.io/ace/) for a broader automated audit that includes browser checks. The [W3C accessibility techniques](https://www.w3.org/TR/epub-a11y-tech-11/) give examples. Neither automated report can establish that a publication is accessible.

## Comparison with Ace

We ran EPUBLint 0.4.0 with the audit enabled and Ace CLI 1.4.6 separately on the same 26 inputs. The [13 W3C publications](https://github.com/w3c/epub-tests/tree/a5cbe27869c1dcf5c93f28852d89f735a38e14c7/tests) are a small selection of content, layout, navigation and language tests. We chose them for their simple local resources. These are reading system tests with no expectation of passing an accessibility audit.

Both tools reported all five missing metadata fields and a missing table of contents role in each of the 13 books. They reported a missing language in the same three publications, once in each. EPUBLint also recommended a second language attribute in 34 documents and asked about landmarks in all 13 books. Two publications prompted a manual review of image descriptions.

The [12 small examples](../tests/a11y_samples.py) isolate one change at a time. We compared the topics of the findings by hand, regardless of severity. A dash means no finding for that example.

| Example | EPUBLint | Ace |
| --- | --- | --- |
| Starting publication | — | — |
| Missing image alternative | A11Y-001 | image-alt |
| Empty alternative for decoration | A11Y-003, review | — |
| Described image | A11Y-002, review | — |
| Missing language on the document | A11Y-004 | html-has-lang |
| Missing package language | A11Y-020 | epub-lang |
| Empty heading | A11Y-007 | empty-heading |
| Skipped heading level | A11Y-006 | heading-order |
| Missing hazard declaration | A11Y-012 | metadata-accessibilityhazard |
| Table without marked headers | A11Y-008, warning | — |
| Broken aria-labelledby reference | RSC-005 | — |
| Pale text on white | — | color-contrast |

The last row is a reason to run both. EPUBLint sees a syntactically valid color declaration. Ace evaluates the resulting contrast. The two tools also differ in what they ask a human to inspect.

### Time and memory

Each cell gives EPUBLint first, then Ace. The 100-chapter book uses [generated placeholder text](../tests/books.py). No unpublished books were used.

| Inputs | Median elapsed ms | Peak RSS MiB per book, median across books |
| --- | ---: | ---: |
| 13 W3C publications | 2.273 / 791.230 | 2.031 / 584.344 |
| 12 small examples | 2.155 / 740.674 | 1.984 / 503.328 |
| One 100-chapter book | 9.454 / 3517.772 | 2.953 / 1348.609 |

We ran three fresh processes per book for each tool on an Apple M2 with 8 GB RAM. We took the median for each book before summarizing across books. Elapsed time includes startup, checking, report output and exit. EPUBLint writes JSON. Ace writes its standard reports and launches a browser. This measures the cost of each workflow. It cannot predict equal-coverage performance.

EPUBLint peak RSS comes from `wait4`. For Ace we made one separate memory run per book, sampling the combined RSS of the process and its descendants with `ps`, waiting 40 ms between snapshots. Sampling can miss short peaks and reparented processes. The sum can count shared pages more than once. Treat the browser memory figures as estimates. We used Node 26.0.0, Puppeteer 24.43.1 and Chrome for Testing 148.0.7778.97.

### Reproduce the comparison

Use the W3C revision linked above. Install Ace in a separate directory and let it install its browser. Follow the [build instructions](../README.md#build-from-source) for the CLI. Run the commands below from the EPUBLint checkout with `work` set to an empty scratch directory and `w3c` set to the W3C checkout.

```sh
npm install --prefix "$work" @daisy/ace-cli@1.4.6
python3 tools/pack.py "$w3c/tests" "$work/books" > "$work/paths"
python3 tools/compare_ace.py ace "$work/books" --binary "$work/node_modules/.bin/ace" > "$work/ace.jsonl"
python3 tools/compare_ace.py epublint "$work/books" --binary build/epublint > "$work/epublint.jsonl"
```

The [comparison script](../tools/compare_ace.py) verifies the selected fixture contents, checks that each run produced a report and checks that each tool reports a consistent list of finding IDs across its own runs. It prints one row per input and discards the detailed reports.
