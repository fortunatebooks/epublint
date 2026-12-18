# EPUBLint development roadmap

The first release answered a question we had when we started this project. Could we check an EPUB quickly enough to run the validator every time someone exports a book? On the books we tested, yes.

The next question was what a clean report means. That led us to test the rules in pairs.

We haven’t set release dates. We'll move work between versions as we learn more from real books and bug reports.

## 0.1 — A working validator · Released

[Version 0.1.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.1.0) ships an offline browser app, a native command-line tool and an embeddable library. It checks EPUB 2 and EPUB 3, supports batch runs and can reuse results across edits.

We agreed with EPUBCheck on all 687 whole-book verdicts in the EPUBCheck and W3C sets we ran. We reported the same diagnostic IDs and severities on 669 of them. That gap matters. Two validators can reject the same book for different reasons. The [test results](results.md) break down the differences.

## 0.2 — Find the errors we're missing · Released

An early build accepted `<p colspan="3">`. Fixing it was easy. The more useful change was to put a valid book beside each broken one and run both through the validator. That caught a mistake in our own code when two spellings of the same page position looked like a conflict.

[Version 0.2.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.2.0) adds checks for list and table markup, picture sources, landmarks, CSS property names, inline SVG, MathML, fixed-layout overrides and media overlays. We also stopped reporting duplicate resources when two different URLs failed to resolve.

The [results](results-0.2.md) cover 84 pairs, the public regression suites and eight books we kept aside until the end. We'll keep adding pairs when people report gaps. A tiny example that shows what should pass and what should fail is especially helpful.

## 0.3 — Make the report easier to act on · Released

If 80 chapters point to the same missing stylesheet, the author probably has one thing to fix. [Version 0.3.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.3.0) groups those findings in the browser and lets you expand the card to see every location. JSON keeps the individual findings.

We suggest a path or ID when there's a clear match. You can turn on source excerpts for one book at a time in the browser. Saved browser reports always leave those lines out. See the [integration guide](embedding.md#help-for-an-editor) for CLI and library options.

## 0.4 — Accessibility checks

Start with an optional audit that can run during editing. Reuse the document structure we already read to check image alternatives, document language, headings, landmarks, table headers, ARIA references and accessibility metadata.

A missing image description is different from a poor one. The report should distinguish rule violations, warnings and questions for a human reviewer. An automated pass can't establish that a book is accessible.

Compare the results with [Ace by DAISY](https://daisy.github.io/ace/) on the same public books. Publish which checks overlap, where the tools disagree and which checks need a rendering engine. Measure elapsed time and memory alongside coverage. Contrast and visibility are good examples of why we'd want to evaluate a separate rendered pass.

## 0.5 — Check a book while it's being edited

Let callers pass an unpacked directory or a collection of named byte buffers. An editor could then validate a chapter before it writes a ZIP file. The final export still needs a separate archive integrity check.

Track which documents depend on a changed resource. Removing an ID in chapter 12 should flag a broken link in chapter 3, even if chapter 3 hasn't changed. Compare every incremental result with a fresh validation before making reuse more aggressive. Explore an opt-in cache across restarts with explicit limits and a way to clear it.

## 0.6 — Make installation and integration simpler

Priorities include signed Windows builds, notarized Mac downloads, Homebrew and WinGet packages, and convenient Python and JavaScript bindings. We'd also like a GitHub Action, an editor extension and translated diagnostics. Stable finding IDs should let integrations work across languages.

## 0.7 — Check more real-world EPUBs

Work through disagreements with EPUBCheck, starting with books that get a different verdict. Keep EPUB 2 and EPUB 3 examples side by side where the rules differ. Make it easy to reproduce the comparison without sharing a manuscript.

## 0.8 — Handle difficult files predictably

Test damaged archives and very large books. Measure memory, work and diagnostic limits. Cover paths that stop early, including the ones that fail before we can open a package.

## 0.9 — Settle the integration contract

Give applications a way to tell which checks ran and whether they finished. Publish the JSON schema, exercise the C ABI with existing clients and document how an integration can handle a newer validator.

## 1.0 — A release people can depend on

Before calling the project 1.0, we want documented coverage and known differences for each supported EPUB version, a stable C API and JSON contract, and repeatable tests for malformed archives and large publications. A reader should be able to tell which checks ran, which were skipped and whether validation finished.

## What we'll measure along the way

For each release, publish the test inputs we can share, exact tool versions and commands. Track missed errors, false alarms and diagnostic agreement alongside median and tail latency, peak memory, CPU time, binary size and the cost of a one-chapter edit. Separate fresh processes from long-running sessions. Keep full archive checks enabled when comparing optimizations.

If you find a gap, [open an issue](https://github.com/fortunatebooks/epublint/issues) with the version, expected behavior and a small invented example. A few lines of markup are often enough. Please leave unpublished books and unredacted reports out of public issues.
