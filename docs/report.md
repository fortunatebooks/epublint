# Reading a report

An editor needs two answers. Did EPUBLint find an error? Did it finish checking the book?

If a table of contents points to a heading that doesn't exist, the answer to both questions can be yes. If part of a book is encrypted, the check can end with a warning and no errors. The editor should tell the author that some content went unchecked.

## A decision for each book

Read `validation.status` and `validation.complete` together. These fields were added in 0.9. For a batch, read one JSON object per line in input order. The command exits with the highest status in the batch.

| Status | Complete | Suggested display |
| --- | --- | --- |
| 0 | true | Passed the selected checks. Show any warnings and review questions. |
| 1 | true | Show the errors and where to fix them. |
| 0 or 1 | false | Check incomplete. Keep the findings that are available. |
| 2 | false | Could not run the check. Inspect the input path and options. |

A complete report covers the [rules implemented in this version](validation.md). Store acceptance and a human accessibility review are separate questions. A command-line usage error, an allocation failure or an output error can leave you without a report. Check the exit status, the number of reports and the JSON itself.

This is a complete report for a small book with no images, audio or fonts.

```json
{
  "checker": {
    "checkerName": "EPUBLint",
    "checkerVersion": "EPUBLint 1.0.0",
    "nFatal": 0,
    "nError": 0,
    "nWarning": 0
  },
  "messages": [],
  "schemaVersion": 1,
  "validation": {
    "status": 0,
    "complete": true,
    "checks": {
      "archive": "complete",
      "container": "complete",
      "package": "complete",
      "documents": "complete",
      "stylesheets": "complete",
      "media": "notApplicable",
      "references": "complete",
      "accessibility": "disabled"
    }
  }
}
```

## Which checks ran?

The values in `validation.checks` describe groups of rules. A group marked `complete` can include valid results reused from an editing session.

| Value | Meaning |
| --- | --- |
| `complete` | The selected work in this group finished. It may have found errors. |
| `partial` | Work started but some part could not finish. A required file might be missing, unreadable or too large. |
| `skipped` | The validator could not get far enough to start this group. |
| `disabled` | The caller left an optional check off. |
| `notApplicable` | There was no work of this kind, for example a ZIP check on a draft folder. |

If one rendition cannot be read, a later success in a different rendition cannot turn the whole check green. A partial group is a conservative signal. The validator may have checked some individual files in full.

| Key | Scope |
| --- | --- |
| `archive` | ZIP structure and integrity, including entries outside the manifest. Always `notApplicable` for a folder or named buffers. |
| `container` | Container XML, package discovery and supported control files. |
| `package` | The declared packages, including metadata, manifest and reading order. |
| `documents` | Local XML resources in the manifest, including XHTML, navigation, SVG, SMIL and inline CSS. |
| `stylesheets` | Local CSS files in the manifest. |
| `media` | Local binary resources and the signature checks available for their types. |
| `references` | Publication relationships, including links and fragment targets. An unreadable source can leave links undiscovered. |
| `accessibility` | Optional [static accessibility checks](accessibility.md) on the package and content documents. |

EPUBLint never downloads remote files. It also skips signature checks on fonts with recognized obfuscation. When either exclusion applies, `validation.excluded` gives counts of `remote` and `obfuscated` manifest items across the renditions examined. Those exclusions are part of the defined scope. An encrypted chapter that cannot be read does make the check incomplete.

A declaration that cannot be processed as a publication resource can
lead to both an error and a partial check. For example, a manifest might
give one file two different media types. Resolving the conflicting entries
lets EPUBLint pick the right checks on the next run.

## Showing findings

Use the totals in `checker`. The number of errors is `nFatal + nError`. The accessibility error and warning counts are subsets of their respective totals. Questions in `nReview` need a person to answer them and do not change the status.

When `checker.messagesTruncated` is true, the validator kept a sample. It can finish checking a book even when the full list of messages would be too long. Counts cover everything found before the check ended.

Expect an array of `locations`, sometimes empty. Lines and columns start at one and can be absent. When the caller enables excerpts, the text can include manuscript content. Paths, IDs, messages and suggestions can also contain private information. Display these as text. Keep reports out of public logs.

With dependency reporting enabled, each pair in `dependencies.links` indexes `dependencies.paths` from zero, source first. Use a full refresh if the report is incomplete or `dependencies.truncated` is true. A missing relationship in a partial list tells you very little.

## Versioning

EPUBLint 1.x keeps the v1 JSON contract. Existing fields keep their types
and meanings. New fields may appear, and an update can find new problems
in a book that used to pass. Keep the version of the validator alongside
the report if you need to reproduce a decision.

The [v1 schema](../schema/report-v1.schema.json) uses [JSON Schema Draft 2020-12](https://json-schema.org/draft/2020-12/). Validate each object separately. The schema checks data shapes and basic consistency. An application still needs to check relationships such as whether indexes fit the paths array.

* Use `schemaVersion` to select the reader and `checker.checkerVersion` to identify the build. A new rule, code or translation can ship within the same schema version.
* Ignore extra fields and unfamiliar check names. Keep unfamiliar diagnostic IDs and display the supplied message. Use severity for decisions. Wording, order, suggestions and the number of findings can change.
* If `schemaVersion` is missing, the report predates v1. Coverage is unknown. For an unfamiliar version, preserve the original report and ask for a compatible reader. Never treat missing fields as success.
* The [C ABI](embedding.md) has its own version. The v1 ABI retains existing function signatures, layouts, status values and ownership rules. A function added later in ABI 1 still requires a library that provides it. Build against the oldest API you need, or look up optional functions at runtime.

To run the schema checks from a source checkout, use a Python environment with [jsonschema](https://python-jsonschema.readthedocs.io/en/stable/validate/) installed. The validator itself needs no Python packages.

```sh
python3 -m pip install 'jsonschema>=4.18,<5'
python3 tests/report.py build/epublint --require-schema
```

For a larger check, put one path per line in a UTF-8 file. The [corpus
test](../tools/check_reports.py) checks the schema, exit codes, message
counts, coverage and dependency indexes for all eight combinations of
excerpts, accessibility and dependency reporting. It only prints totals
on success or an input number and a reason on failure.

```sh
python3 tools/check_reports.py --epublint build/epublint --paths books.txt --all-options
```
