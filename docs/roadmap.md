# EPUBLint development roadmap

The first release answered a question we had when we started this project. Could we check an EPUB quickly enough to run the validator every time someone exports a book? On the books we tested, yes.

The harder question is what a clean report means. That's where most of the work on the next release will go.

We haven’t set release dates. We'll move work between versions as we learn more from real books and bug reports.

## 0.1 — A working validator · Released

[Version 0.1.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.1.0) ships an offline browser app, a native command-line tool and an embeddable library. It checks EPUB 2 and EPUB 3, supports batch runs and can reuse results across edits.

We agreed with EPUBCheck on all 687 whole-book verdicts in the EPUBCheck and W3C sets we ran. We reported the same diagnostic IDs and severities on 669 of them. That gap matters. Two validators can reject the same book for different reasons. The [test results](results.md) break down the differences.

## 0.2 — Find the errors we're missing

A paragraph with a `colspan` attribute slipped through an early build. We fixed that case, but it raised a useful question. How many other perfectly good attributes are we accepting on the wrong elements?

* Test attribute placement, value constraints and nesting systematically across EPUB versions.
* Extend the package, navigation, CSS, SVG, MathML, fixed-layout and media overlay checks. Start with cases where a mistake changes whether the book passes.
* Generate small books with one deliberate defect each. Keep a valid counterpart beside each one so we catch false alarms too.
* Investigate differences with EPUBCheck down to individual findings. Where we intentionally disagree, document the rule and keep a regression test.

We'll keep a separate set of books out of day-to-day development so we can measure progress on inputs we haven't tuned for.

## 0.3 — Make the report easier to act on

If 80 chapters link to a missing stylesheet, the author probably has one thing to fix. Group those findings in the interface and let the reader expand the group to see every affected location. Keep the individual findings available to tools that consume JSON.

For broken links, show the source location and suggest a likely target when there's a good match. Add plain-language explanations, links to the relevant rules and optional source excerpts. Keep excerpts out of exported reports by default.

## 0.4 — Accessibility checks

Start with an optional audit that can run during editing. Reuse the document structure we already read to check image alternatives, document language, headings, landmarks, table headers, ARIA references and accessibility metadata.

A missing image description is different from a poor one. The report should distinguish rule violations, warnings and questions for a human reviewer. An automated pass can't establish that a book is accessible.

Compare the results with [Ace by DAISY](https://daisy.github.io/ace/) on the same public books. Publish which checks overlap, where the tools disagree and which checks need a rendering engine. Measure elapsed time and memory alongside coverage. Contrast and visibility are good examples of why we'd want to evaluate a separate rendered pass.

## 0.5 — Check a book while it's being edited

Let callers pass an unpacked directory or a collection of named byte buffers. An editor could then validate a chapter before it writes a ZIP file. The final export still needs a separate archive integrity check.

Track which documents depend on a changed resource. Removing an ID in chapter 12 should flag a broken link in chapter 3, even if chapter 3 hasn't changed. Compare every incremental result with a fresh validation before making reuse more aggressive. Explore an opt-in cache across restarts with explicit limits and a way to clear it.

## 0.6 — Make installation and integration simpler

Priorities include signed Windows builds, notarized Mac downloads, Homebrew and WinGet packages, and convenient Python and JavaScript bindings. We'd also like a GitHub Action, an editor extension and translated diagnostics. Stable finding IDs should let integrations work across languages.

## 1.0 — A release people can depend on

Before calling the project 1.0, we want documented coverage and known differences for each supported EPUB version, a stable C API and JSON contract, and repeatable tests for malformed archives and large publications. A reader should be able to tell which checks ran, which were skipped and whether validation finished.

## What we'll measure along the way

For each release, publish the test inputs we can share, exact tool versions and commands. Track missed errors, false alarms and diagnostic agreement alongside median and tail latency, peak memory, CPU time, binary size and the cost of a one-chapter edit. Separate fresh processes from long-running sessions. Keep full archive checks enabled when comparing optimizations.

If you find a gap, [open an issue](https://github.com/fortunatebooks/epublint/issues) with the version, expected behavior and a small invented example. A few lines of markup are often enough. Please leave unpublished books and unredacted reports out of public issues.
