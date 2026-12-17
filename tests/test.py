import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from books import book, changed, pack, page, CHAPTER, CONTROL, NAV, OPF, STYLE

CLI = Path(sys.argv.pop(1)).resolve()


class CliTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.path = self.folder / "旅 — قصة.epub"

    def run_cli(self, *args, status=0):
        p = subprocess.run([CLI, *args], capture_output=True, timeout=10)
        self.assertEqual(p.returncode, status, (p.stdout[:1000], p.stderr[:500]))
        return p

    def check(self, data, code=None, *, warning=False):
        self.path.write_bytes(data if isinstance(data, bytes) else pack(data))
        exit_code = int(bool(code) and not warning)
        raw = self.run_cli(self.path, "--json", "-", "--quiet", status=exit_code).stdout
        report = json.loads(raw)
        issues = report["messages"]
        checker = report["checker"]
        self.assertTrue(checker["checkerVersion"].startswith("EPUBLint "))
        for sev in ("Error", "Fatal", "Warning"):
            self.assertEqual(checker["n" + sev], sum(x["severity"] == sev.upper() for x in issues))
        if code:
            self.assertIn(code, [x["ID"] for x in issues])
            return next(x for x in issues if x["ID"] == code)
        self.assertEqual(issues, [])

    def test_valid_and_zip64(self):
        for v3 in (False, True):
            self.check(book(v3))
            self.check(pack(book(v3), force_zip64=True))

    def test_container(self):
        d = book()
        self.check(b"bad", "PKG-003")
        self.check(pack(d)[:-10], "PKG-004")
        self.check(pack(d, compress_mime=True), "PKG-007")
        self.check({**d, "mimetype": b"application/epub+zip\n"}, "PKG-007")
        self.check({**d, "../x": "x"}, "PKG-009")
        self.check({**d, "EPUB/STYLE.css": "x"}, "OPF-060")
        self.check({**d, "Straße": "", "STRASSE": ""}, "OPF-060")
        self.check({**d, "e\u0301": "", "é": ""}, "OPF-060")
        self.check({**d, "odd name": "x"}, "PKG-010", warning=True)
        for key, code in [("mimetype", "PKG-006"), (CONTROL, "RSC-002"), (OPF, "OPF-002"), (STYLE, "RSC-001")]:
            with self.subTest(key=key):
                self.check({k: v for k, v in d.items() if k != key}, code)
        self.check(pack(d).replace(b"application/epub+zip", b"application/epub+zIp"), "PKG-004")

    def test_metadata_and_spine(self):
        edits = [
            ('version="3.0"', 'version="4.0"', "OPF-001"),
            ('unique-identifier="uid"', 'unique-identifier="bad"', "OPF-030"),
            ("2024-02-29", "2023-02-29", "RSC-005"),
            ('properties="nav"', '', "RSC-005"),
            ('idref="ch"', 'idref="bad"', "OPF-049"),
            ('idref="ch"', 'idref="ch" linear="no"', "OPF-033"),
            ('id="ch"', 'id="ch" fallback="ghost"', "OPF-040"),
            ('id="css"', 'id="css" fallback="css"', "OPF-045"),
            ("text/chapter.xhtml", "text/chapter.xhtml#x", "OPF-091"),
            ("<dc:language>en", "<dc:language>en_US", "OPF-092"),
        ]
        for old, new, code in edits:
            with self.subTest(old=old, code=code):
                self.check(changed(book(), OPF, old, new), code)

    def test_xhtml(self):
        examples = [
            ('<p id="start"><div /></p>', "RSC-005"),
            ('<p id="start"/><p id="start"/>', "RSC-005"),
            ('<p id="start"><a href="#start"><a href="#start"/></a></p>', "RSC-005"),
            ('<p id="start"><i></p>', "RSC-016"),
            ('<p id="start"><script>void(0)</script></p>', "OPF-014"),
            ('<p id="start"><a href="file:///foo">file</a></p>', "RSC-030"),
            ('<p id="start"><a href="%2e%2e/../../foo">x</a></p>', "RSC-026"),
            ('<p id="start"><a href="missing.xhtml">x</a></p>', "RSC-007"),
            ('<p id="start"><a href="bad%XX">x</a></p>', "RSC-020"),
        ]
        for text, code in examples:
            with self.subTest(text=text):
                self.check({**book(), CHAPTER: page(text)}, code)
        self.check(changed(book(False), CHAPTER, "</p>", '<img src="x.jpg"/></p>'), "RSC-005")
        self.check({**book(), CHAPTER: '<!DOCTYPE html [<!ENTITY x SYSTEM "file:///forbidden">]>'
                    '<html xmlns="http://www.w3.org/1999/xhtml">&x;</html>'}, "HTM-003")
        self.check({**book(), CHAPTER: page("<div>" * 260 + "</div>" * 260)}, "LINT-001")
        self.check({**book(), CHAPTER: page('<p id="start">' + "文" * 200000 + "</p>")})

    def test_navigation_and_css(self):
        problem = self.check(changed(book(), NAV, "#start", "#absent"), "RSC-012")
        loc = problem["locations"][0]
        self.assertEqual((loc["path"], loc["line"]), (NAV, 3))
        self.assertGreater(loc["column"], 0)
        self.check(changed(book(), NAV, 'epub:type="toc"', 'epub:type="landmarks"'), "RSC-005")
        self.check(changed(book(False), "EPUB/toc.ncx", "example", "different"), "NCX-001")
        self.check(changed(book(), CHAPTER, "../style.css", "../%73tyle.css"))
        self.check({**book(), STYLE: 'p:after {content: "url(ghost.png)";}'})
        self.check({**book(), STYLE: "a { color: red;"}, "CSS-008")
        self.check({**book(), STYLE: "p {direction:rtl}"}, "CSS-001")
        self.check({**book(), STYLE: '@import "ghost.css";'}, "RSC-007")
        self.check({**book(), STYLE: 'p {background:url("ghost.png")}'}, "RSC-007")
        self.check({**book(), STYLE: 'p {background:url("ghost.png")}', "EPUB/ghost.png": b"x"}, "RSC-008")

    def test_reports_and_modes(self):
        valid, invalid = self.path, self.folder / "bad.epub"
        valid.write_bytes(pack(book()))
        invalid.write_bytes(pack(changed(book(), CHAPTER, "start", "other")))
        report = self.folder / "report.json"
        self.assertFalse(self.run_cli(valid, "--json", report, "--quiet").stdout)
        self.assertEqual(json.loads(report.read_bytes())["messages"], [])
        args = [valid, invalid, valid, "--json", "-"]
        reference = self.run_cli(*args, status=1).stdout
        self.assertEqual(len(reference.splitlines()), 3)
        for mode in (["--jobs", "3"], ["--incremental"]):
            self.assertEqual(reference, self.run_cli(*mode, *args, status=1).stdout)
        self.run_cli("--json", valid, valid, status=2)
        self.run_cli("--jobs", "0", valid, status=2)
        self.run_cli(self.folder / "missing.epub", status=2)
        self.run_cli("--jobs", "2", "--incremental", valid, status=2)
        self.run_cli("--version")
        self.run_cli("--help")


if __name__ == "__main__":
    unittest.main()
