# EPUBLint development roadmap

The first release answered a question we had when we started this project. Could we check an EPUB quickly enough to run the validator every time someone exports a book? On the books we tested, yes.

The next question was what a clean report means. That led us to test the rules in pairs.

Here’s what shipped in each release and [what we want to try next](#what-we-want-to-try-next).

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

## 0.4 — Accessibility checks · Released

[Version 0.4.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.4.0) adds optional accessibility checks. The report asks for a human decision when the markup alone can't answer a question. For example, an empty image alternative can be exactly right for a decorative border.

The [comparison with Ace by DAISY](accessibility.md) includes a useful counterexample. Ace spotted pale text on a white background. Our static check had no way to see the contrast. Keep a rendered pass and a human review in the process.

## 0.5 — Check a book while it's being edited · Released

An editor can now [check a folder or a collection of named buffers](embedding.md#check-a-draft-before-export) without packing a ZIP. [Version 0.5.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.5.0) can also return the local links between files. Our regression test removes a heading ID in chapter 37 and checks both the table of contents and the link in chapter 36.

The optional [restart experiment](embedding.md#experiment-with-reopening-an-unchanged-book) remembers only clean, unchanged exports. For an edited chapter, a live session saves more work. Either way, check the finished archive before publication.

## 0.6 — Make installation and integration simpler · Released

[Version 0.6.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.6.0) adds a [Mac app](mac.md) with a single drop area and a report you can copy or save. The app and the native Mac tools are signed and notarized. Windows builds have verifiable GitHub build records. They still need a Windows publisher signature.

There are [installable packages](integrations.md) for Python, Node.js, VS Code and Debian, a GitHub Action and [Homebrew and WinGet files](distribution.md) for packagers. Try the browser’s **Tips** menu or `--language fr` to read repair suggestions in another language. The original technical message stays next to the translation.

## 0.7 — Check more real-world EPUBs · Released

We started with a stylesheet that EPUBCheck accepted and EPUBLint rejected. The first malformed byte was in a comment. [Version 0.7.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.7.0) now points to the right line and column. It also reports both locations for a repeated ID and checks the total time for read-along books.

We compared another 47 books from DAISY and Readium. The [results and instructions](results-0.7.md) show how to compare a set of books by number without putting the names or text into a bug report.

## 0.8 — Handle difficult files predictably · Released

A book with a link on every line used to cost us a lot of memory. [Version 0.8.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.8.0) checks simple links as soon as it knows their targets and keeps a smaller index of IDs. It also streams large chapters and reports where a processing limit stopped the check.

We [measured the difference](results-0.8.md) with generated chapters containing up to 500,001 links. We tested damaged archives, too, including a case where a broken ZIP prevented us from reading the last part of a chapter.

## 0.9 — Settle the integration contract · Released

An editor needs to know when a check couldn’t finish. An encrypted chapter is a good example. The rest of the book might pass, but a green tick would give the author the wrong impression.

[Version 0.9.0](https://github.com/fortunatebooks/epublint/releases/tag/v0.9.0) reports which checks finished, including when there are more findings than we can show. Read the [report guide](report.md) or see [what happened when we gave six old programs the new library](results-0.9.md).

## 1.0 — A release people can depend on · Released

[Version 1.0.0](https://github.com/fortunatebooks/epublint/releases/tag/v1.0.0) keeps the [C interface](embedding.md#upgrading-a-library) and [JSON format](report.md#versioning) stable for the 1.x series. We tested the new shared library with applications built against three earlier releases. If you use CMake, the SDK includes a working project you can build straight from the download.

If you’re checking a book for someone else, the offline browser app can now save a text report. You can send the corrections to an editor without asking them to read JSON.

We’ve documented [which rules apply to each EPUB version](validation.md#epub-2-and-epub-3). The [three-way comparison](results-1.0.md) covers EPUBCheck, epubveri and EPUBLint on the same books. You can recalculate the figures without downloading a single EPUB.

## What we want to try next

We’d like more examples of books that pass one validator and fail another. Two errors with the same ID can point to different problems, so the most useful report includes the bit of markup that caused the disagreement. We’ll turn those into small test cases with a correct version alongside each one.

The next question for [accessibility](accessibility.md) is which checks need a rendered page. We’ll compare more examples against Ace by DAISY. A missing heading or table header is something we can often flag in the markup. Contrast can depend on the fonts, the background and which styles a reading system actually applies. We want to keep the default check lightweight and make it clear when a book needs a closer look.

## What we'll keep measuring

For each release, publish the test inputs we can share, exact tool versions and commands. Track missed errors, false alarms and diagnostic agreement alongside median and tail latency, peak memory, CPU time, binary size and the cost of a one-chapter edit. Separate fresh processes from long-running sessions. Keep full archive checks enabled when comparing optimizations.

If you find a gap, [open an issue](https://github.com/fortunatebooks/epublint/issues) with the version, expected behavior and a small invented example. A few lines of markup are often enough. Please leave unpublished books and unredacted reports out of public issues.
