# What a validation result covers

Use EPUBLint while editing or before handing off an export. A clean report
means the implemented checks found no errors. It cannot establish that a
publication meets every rule in [EPUB 3.3](https://www.w3.org/TR/epub-33/)
or that a particular store or reading system will accept it. Use the
[official checker](https://www.w3.org/publishing/epubcheck/) for a final
conformance check.

## How to read a finding

A typical broken link produces `RSC-012` at the element containing the link.
Check the target spelling, the case of its filename and the ID in the target
document. Fix malformed XML first. If parsing stopped early, the validator
may have only a partial picture of a document.

| Signal | Interpretation |
| --- | --- |
| Review | A question for the person checking the book. Appears only in an [accessibility audit](accessibility.md). |
| Warning | The validator found a potential problem. Warnings alone allow a successful exit. |
| Error | A rule failed. The validator can often continue checking the rest of the publication. |
| Fatal | A resource or the book could not be checked completely. A fatal finding counts as a rejection. |
| `LINT-001` | A resource or processing limit was reached. Treat the check as incomplete. |
| `LINT-002` | The input was unavailable or unreadable. The CLI returns 2. |
| `LINT-101`, `LINT-102` | An unrecognized font or media header merits inspection. |

The [embedding guide](embedding.md) covers return codes, JSON and ownership.
Compare severity and ID when tracking regressions. Some rules share the
same [EPUBCheck message ID](https://www.w3.org/publishing/epubcheck/docs/messages/),
especially `RSC-005` for markup errors. Position and message explain the
specific problem.

## EPUB 2 and EPUB 3

EPUBLint reads the `version` on each OPF package. An
[EPUB 2.0.1](https://idpf.org/epub/20/spec/OPF_2.0.1_draft.htm) book uses
`2.0`. [EPUB 3.3](https://www.w3.org/TR/epub-33/) still uses `3.0`.
Writing `3.3` in the package will produce `OPF-001`. When an archive has
multiple renditions we check each declared package. A broken or inaccessible
rendition can leave the [report incomplete](report.md).

Both versions get the ZIP, XML, metadata, manifest, spine and link checks
described below. Here are some differences you can see when editing a book.

| Part of the book | EPUB 2 | EPUB 3 |
| --- | --- | --- |
| Table of contents | The spine needs a `toc` that identifies an NCX. We check the NCX and its targets. | Exactly one manifest item must have the `nav` property. We check the XHTML navigation and its targets. If an NCX is present we also check the spine's `toc`. |
| Package | Checks include legacy dates, creator roles and repeated spine references. | Checks include one unrefined `dcterms:modified` timestamp in UTC, metadata refinements, manifest properties and rendition overrides. |
| Chapter | Checks include the [OPS 2 vocabulary](https://idpf.org/epub/20/spec/OPS_2.0.1_draft.htm). A `style` element needs a `type`. A `section` is an error. | A CSS `style` element can omit its `type`. A `section` is allowed. The obsolete `acronym` element is an error. |
| Fixed layout and read-along books | EPUB 3 layout and media overlay rules do not apply. Vendor extensions have limited coverage. | We check selected viewport, layout, media overlay and timing rules. We don't play the audio or render pages. |

### Known differences from EPUBCheck

* **EPUB 2.** Both validators reject `colspan` on a paragraph. On a table
  cell EPUBLint also rejects `colspan="two"`. EPUBCheck 5.4.0 accepts that
  [test case](results-0.2.md). Use a number such as `2`.
* **EPUB 3.** EPUBLint rejects [invalid text encoding in a CSS comment](results-0.7.md#the-stylesheet-with-a-bad-byte)
  even if the rest of the stylesheet parses. EPUBCheck 5.4.0 accepts the
  affected IDPF sample. Resave the whole stylesheet as UTF-8.
* **Both versions.** We check resource bytes against the ZIP checksum.
  In a [test with 18 damaged copies](results-0.8.md#where-we-took-longer)
  we reported `PKG-004` on all 18. EPUBCheck 5.4.0 accepted them all.
  In the other direction, EPUBCheck runs schema rules we haven't implemented.
  Even two reports with identical counts can [describe different mistakes](results-0.7.md#the-same-verdict-can-hide-a-different-problem).

The [paired version examples](../tests/versions.py) exercise the same edits
in both versions. A matching verdict on that set doesn't guarantee full
coverage of either specification.

## Coverage by layer

| Layer | Where to look | Scope and boundaries |
| --- | --- | --- |
| Archive | [archive.cpp](../src/archive.cpp) | Stored and Deflate members, selected ZIP64 records, data descriptors, entry boundaries, local and central headers, mimetype, duplicate paths, Unicode normalization, case collisions, size and CRC. Split and ZIP-encrypted archives are unsupported. |
| Container | [container.cpp](../src/container.cpp) | Rootfiles, selected rendition metadata, mapping, signatures and encryption markup. No cryptographic signature verification or content decryption. |
| Package | [package.cpp](../src/package.cpp), [metadata.cpp](../src/metadata.cpp) | Metadata, identifiers, dates, languages, refinements, manifest, fallback chains, spine references, rendition overrides, media durations and selected collection and profile rules. Coverage of extension vocabularies and profiles is partial. |
| XML | [xml.cpp](../src/xml.cpp) | Expat reports well-formedness and namespace errors. The validator checks encoding and selected document types and limits entity handling. It does not fetch external DTDs. |
| XHTML | [rules.hpp](../src/rules.hpp), [attributes.hpp](../src/attributes.hpp), [content.cpp](../src/content.cpp) | Element placement, versioned attribute applicability, ordered list values, definition groups, duplicate IDs, links, picture source order, table sections, navigation and selected ARIA rules. Optional [static accessibility checks](accessibility.md). No full HTML schema or browser interpretation. |
| SVG, MathML, NCX and SMIL | [content.cpp](../src/content.cpp) | Selected roots, namespaces, properties, MathML operand counts, references, labels, overlay timing and structure. No complete grammar for these languages. |
| CSS | [css.cpp](../src/css.cpp) | Token boundaries, comments, escapes, delimiters, property name syntax and selected rule and declaration structure, imports and URL references. No full property or value grammar, cascade or layout engine. |
| Media | [publication.cpp](../src/publication.cpp) | Selected signatures and manifest types. ZIP integrity is checked separately. A matching signature cannot establish that every frame, glyph or pixel will decode. |
| Links | [url.cpp](../src/url.cpp), [publication.cpp](../src/publication.cpp) | Resolve local paths and fragments, check manifest and spine relationships, declared features, supported fallbacks and remote resource rules. No network access or complete EPUB CFI interpretation. |

For inline CSS in a `style` attribute, the reported location is the opening
tag. The XML parser normalizes whitespace and expands character references,
so a column in the resulting attribute value may have no exact match in the
source. For a separate stylesheet we report the CSS token itself.

### A table example

The HTML [table model](https://html.spec.whatwg.org/multipage/tables.html#attr-tdth-colspan)
allows `colspan` on `td` and `th`. For example, this EPUB 3 XHTML fragment
has a header spanning two columns.

```xml
<table>
  <tr><th id="group" colspan="2">Group</th></tr>
  <tr><td headers="group">A</td><td headers="group">B</td></tr>
</table>
```

On `<p colspan="3">Text</p>`, the attribute is misplaced and EPUBLint emits
`RSC-005`. The rule table distinguishes `td` from `th` even though both are
cells. For EPUB 3, the engine also checks the integer bounds on spans and
resolves `headers` to header cells in the same table. It does not build a
full two-dimensional grid to test every possible overlap.

## Large XML documents

For Deflate-compressed XML over 1 MiB, we feed Expat a sequence of blocks.
The bundled decoder takes the fast path when at most 256 KiB of packed
bytes produce the document. It keeps 32 KiB of history in a 128 KiB output
window. The parser finishes each block before the decoder reuses the space.
The last block waits for the decoder to confirm the stream ended correctly.
The other path uses zlib with 64 KiB blocks. Builds with a system copy of
libdeflate use this second path for all large compressed XML.

Both readers check the ZIP size and CRC. The [generated chapter
tests](results-0.8.md) compare peak memory and elapsed time. The memory
figures include startup, the XML parser and any IDs or links we keep.

## Large binary resources

When an archive expands to at least 4 MiB and has a single rendition, the
bundled build can scan local Deflate-compressed binary manifest items of
64 KiB or larger. It skips encrypted and obfuscated entries, XML, CSS, and
resources eligible for the editing cache. The normal reader handles these.
If the candidate set expands to at least 4 MiB across multiple entries, the
largest entries get priority and up to three helpers can join the caller.
Concurrent checks share the helper allowance. A single worker also works.

For binary resources that compress poorly, the decoder looks for groups
of four eight-bit literal codes. Every code must match before the decoder
can use that group. The [measurements](results-0.8.md) explain how this
helps with media that's already compressed.

The [CMake adapter](../cmake/WindowedInflate.cmake) verifies source hashes
before adding hooks to a private copy of libdeflate 1.27. A file worker
refills a 256 KiB input buffer, keeping any unread bytes and room to rewind
one prefetched word. The 256 KiB output buffer retains the most recent
32 KiB for Deflate back-references. The decoder checks distances, the
exact compressed length, expanded size and CRC. Only the first 64 decoded
bytes are retained for the per-resource signature checks. With four workers
the input and output buffers together take up to 2 MiB per validation,
excluding decoder state, threads, reports and other work.

On failure EPUBLint reads the entry through its ordinary path to produce
the same diagnostic in the same place. System libraries, unrecognized
decoder sources and builds with `-DEPUBLINT_WINDOWED_INFLATE=OFF` use the
ordinary path throughout. The [decoder tests](../tests/window.cpp) call the
adapter directly, so fallback cannot mask a broken optimization.

## Processing limits

These are implementation limits for a single check. A file can exceed one
without violating the EPUB specification. MiB and GiB use powers of 1024.

| Resource | Limit |
| --- | ---: |
| Input archive | 4 GiB |
| Central directory | 16 MiB and 65,535 entries |
| Entry | 257 MiB packed, 256 MiB expanded |
| Total expanded entries | 2 GiB |
| Manifest resource work across renditions | 2 GiB |
| Rootfiles | 16 |
| Container, encryption or signatures XML | 4 MiB each |
| Package document | 8 MiB |
| Individual collected metadata text value | 1 MiB |
| Other XML document | 64 MiB |
| XML nesting and attributes | 256 levels, 256 attributes per element |
| Stylesheet and embedded style block | 8 MiB and 4 MiB respectively |
| CSS blocks and function delimiters | 128 levels each |
| Archive path, ordinary URL, document base, viewport value or NCX identifier | 8,192 bytes |
| Accounted metadata, identifiers and references | 500,000 records and 48 MiB of charged data |
| Retained finding details | 1,000 per report |

When a processing limit stops a check, look for `LINT-001` and its
location. The [large chapter tests](results-0.8.md) show how that differs
from reaching the detail limit.

The report still counts findings after the detail limit. JSON then includes
`checker.messagesTruncated`. Report paths and messages are also bounded.
Keep reports private because they can contain filenames and text from an
input.

An editing session admits selected clean resources up to 512 KiB packed.
It uses an estimated 16 MiB budget per generation for compressed bytes,
summaries and overhead. Previous and replacement entries can coexist during
a check. These budgets cover specific data structures. Process RSS also
includes the parser, allocator, application, open reports and concurrent
checks.

For a service accepting untrusted uploads, use a worker process with
host-enforced memory and time limits. Keep input bytes immutable until the
call returns. Choose the worker count to fit the available memory and free
reports promptly.
