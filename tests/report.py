"""Report v1, including the distinction between outcome, coverage and sampling."""
from copy import deepcopy
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

from books import CHAPTER, CONTROL, NAV, OPF, STYLE, book, changed, encrypted, pack, page
from loose import write

CLI = Path(sys.argv.pop(1)).resolve()
SCHEMA = Path(__file__).resolve().parents[1] / "schema/report-v1.schema.json"
require_schema = "--require-schema" in sys.argv
if require_schema:
    sys.argv.remove("--require-schema")
try:
    from jsonschema import Draft202012Validator
except ImportError:
    if require_schema:
        raise
    validator = None
else:
    schema = json.loads(SCHEMA.read_text(encoding="utf8"))
    Draft202012Validator.check_schema(schema)
    validator = Draft202012Validator(schema)


class ReportTest(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "fixture.epub"

    def check(self, items, status, complete, *options, **states):
        if items is not None:
            if "--directory" in options:
                write(self.path, items)
            else:
                self.path.write_bytes(items if isinstance(items, bytes) else pack(items))
        command = [CLI, "--json", "-", "--dependencies", *options, self.path]
        proc = subprocess.run(command, capture_output=True, timeout=10)
        self.assertEqual(proc.returncode, status, proc.stderr[:250])
        data = json.loads(proc.stdout)
        if validator:
            validator.validate(data)
        self.assertEqual(data["schemaVersion"], 1)
        outcome = data["validation"]
        self.assertEqual(outcome["status"], status)
        self.assertIs(outcome["complete"], complete)
        checks = outcome["checks"]
        for key, expected in states.items():
            self.assertEqual(checks[key], expected, checks)
        self.assertEqual(complete, all(v not in {"partial", "skipped"} for v in checks.values()))
        if not complete:
            self.assertTrue(data["dependencies"]["truncated"])
        return data

    def test_complete(self):
        for version in (True, False):
            self.check(book(version), 0, True, archive="complete", container="complete",
                       package="complete", documents="complete", stylesheets="complete",
                       media="notApplicable", references="complete", accessibility="disabled")
        self.check(changed(book(), NAV, "#start", "#typo"), 1, True, "--excerpts",
                   documents="complete", references="complete")

    def test_declarations_in_draft(self):
        self.check(book(), 1, True, "--directory", "--accessibility",
                   archive="notApplicable", accessibility="complete")

    def test_no_input(self):
        self.check(None, 2, False, "--accessibility", archive="skipped", package="skipped",
                   references="skipped", accessibility="skipped")

    def test_stop(self):
        self.check(b"PK", 1, False, archive="partial", container="skipped", package="skipped")
        self.check({**book(), CONTROL: "<container>"}, 1, False, archive="complete",
                   container="partial", package="skipped", references="skipped")
        self.check(changed(book(), OPF, 'version="3.0"', 'version="5.0"'), 1, False,
                   "--accessibility", package="partial", documents="skipped", accessibility="skipped")
        no_items = '<package xmlns="http://www.idpf.org/2007/opf" version="3.0"/>'
        self.check({**book(), OPF: no_items}, 1, False, package="partial",
                   documents="skipped", references="partial")
        self.check({**book(), STYLE: b"/*\xff*/"}, 1, False, stylesheets="partial",
                   documents="complete", references="partial")
        self.check({**book(), CHAPTER: "<bad>"}, 1, False, "--accessibility",
                   documents="partial", accessibility="partial", references="partial")
        markup = '<a href="' + 'x' * 8193 + '"/>'
        data = self.check({**book(), CHAPTER: page(markup)}, 1, False, archive="partial",
                          package="complete", documents="partial", references="skipped")
        self.assertEqual(data["messages"][0]["ID"], "LINT-001")

    def test_missing_and_encrypted(self):
        data = book()
        del data[CHAPTER]
        self.check(data, 1, False, documents="partial", references="partial")
        report = self.check(encrypted(), 0, False, documents="partial", references="partial")
        self.assertEqual([m["ID"] for m in report["messages"]], ["RSC-004"])
        plain = subprocess.check_output([CLI, self.path])
        self.assertIn(b"check incomplete", plain)
        self.assertNotIn(b"no errors", plain)

    def test_excluded_resources(self):
        data = encrypted()
        control = "META-INF/encryption.xml"
        data[control] = data[control].replace(CHAPTER, "EPUB/font.otf").replace(
            "urn:example", "http://www.idpf.org/2008/embedding")
        data["EPUB/font.otf"] = b"original test bytes"
        data = changed(data, OPF, "</manifest>",
                       '<item id="f" href="font.otf" media-type="font/otf"/>'
                       '<item id="a" href="https://example.org/a.mp3" media-type="audio/mpeg"/></manifest>')
        report = self.check(data, 0, True, archive="complete", media="notApplicable")
        self.assertEqual(report["validation"]["excluded"], {"remote": 1, "obfuscated": 1})

    def test_partial_rendition_is_sticky(self):
        for before in (False, True):
            other = '<rootfile full-path="EPUB/other.opf" media-type="application/oebps-package+xml"/>'
            old = '<rootfiles>' if before else '</rootfiles>'
            data = changed(book(), CONTROL, old, old + other if before else other + old)
            self.check(data, 1, False, package="partial", documents="partial",
                       references="partial", archive="complete")

    def test_sampling_is_separate(self):
        chapter = page('<p id="start"/>' + '<p colspan="2"/>' * 1100)
        report = self.check({**book(), CHAPTER: chapter}, 1, True)
        self.assertTrue(report["checker"]["messagesTruncated"])
        self.assertEqual(len(report["messages"]), 1000)
        self.assertEqual(report["checker"]["nError"], 1100)
        self.assertNotIn("truncated", report["dependencies"])

    @unittest.skipIf(validator is None, "Install jsonschema 4 to run schema assertions")
    def test_schema_compatibility(self):
        valid = self.check(book(), 0, True)
        valid["future"] = {"nested": True}
        valid["checker"]["more"] = 1
        valid["validation"]["checks"]["extra"] = "complete"
        self.assertTrue(validator.is_valid(valid))
        for path, value in [(("schemaVersion",), 2), (("checker", "nError"), -1),
                            (("checker", "nFatal"), 1), (("validation", "status"), 1),
                            (("validation", "checks", "package"), "partial"),
                            (("dependencies", "links"), [[0, 1, 2]])]:
            copy = deepcopy(valid)
            parent = copy
            for key in path[:-1]:
                parent = parent[key]
            parent[path[-1]] = value
            self.assertFalse(validator.is_valid(copy), path)


if __name__ == "__main__":
    unittest.main()
