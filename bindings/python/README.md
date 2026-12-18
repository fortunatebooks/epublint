# EPUBLint for Python

Install the wheel for your operating system and processor from the
[GitHub release](https://github.com/fortunatebooks/epublint/releases).
It includes the native engine and runs offline on Python 3.9 or later.

```python
from epublint import validate

result = validate("book.epub")
print("Passed" if result.complete and result.valid else "Check the report")
for finding in result.messages:
    print(finding["ID"], finding["message"])
```

For an editor, keep one session open across revisions.

```python
from epublint import Validator

with Validator() as checker:
    draft = checker.validate_directory("unpacked", dependencies=True)
    final = checker.validate("book.epub", accessibility=True)
    print(final.status, final.cache_hits)
```

Use `validate_bytes(archive)` for an EPUB in memory. Use
`validate_resources({"mimetype": b"application/epub+zip", ...})` for a mapping
of all internal names to bytes or text. Check the exported ZIP separately.

`result.report` holds the full JSON report. Status 0 means no errors were found,
1 means errors were found, 2 means the tool could not run the check.
`result.valid` tests status 0. `result.complete` tells you whether all
selected checks finished. It's `None` with libraries older than 0.9.
The wheel includes `epublint/report-v1.schema.json`. Options take Python
booleans (`True` or `False`). Only request
`excerpts=True` when it is safe to include text from the book in the report.

If building from source, put `bindings/python` on your Python path and use
`Validator(library="/path/to/libepublint.dylib")`, substituting the path
to your own trusted build of the shared library.
