"""Opt-in accessibility checks and nearby examples that should stay quiet."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from books import CHAPTER, NAV, OPF, book, changed, pack
from a11y_samples import comparisons, sample

CLI = Path(sys.argv.pop(1)).resolve()


class Audit(unittest.TestCase):
    def report(self, data, *options):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "input.epub"
            path.write_bytes(pack(data))
            proc = subprocess.run([CLI, *options, "--json", "-", path], capture_output=True, check=False)
        result = json.loads(proc.stdout)
        counts = result["checker"]
        self.assertEqual(proc.returncode, int(bool(counts["nFatal"] or counts["nError"])))
        self.assertEqual("accessibility" in counts, "--accessibility" in options)
        if "--accessibility" in options:
            self.assertTrue(counts["accessibility"])
            if not counts.get("messagesTruncated"):
                for level in ("Error", "Warning"):
                    self.assertEqual(counts["nAccessibility" + level],
                                     sum(m["severity"] == level.upper() and m["ID"].startswith("A11Y-")
                                         for m in result["messages"]))
                self.assertEqual(counts["nReview"], sum(i["severity"] == "REVIEW" for i in result["messages"]))
        return result

    def check(self, data, *expected):
        result = self.report(data, "--accessibility", "--excerpts")
        self.assertCountEqual([i["ID"] for i in result["messages"]], list(expected), result)
        for finding in result["messages"]:
            if finding["ID"].startswith("A11Y-"):
                self.assertTrue(finding["help"])
                self.assertTrue(finding["reference"].startswith("https://www.w3.org/"))
                self.assertGreater(finding["locations"][0]["line"], 0)
        return result["checker"]

    def test_profile_is_explicit(self):
        for name, data in comparisons().items():
            with self.subTest(name=name):
                report = self.report(data)
                self.assertNotIn("nReview", report["checker"])
                self.assertEqual([m["ID"] for m in report["messages"]],
                                 ["RSC-005"] if name == "broken-aria" else [])
        cases = comparisons()
        self.check(cases["metadata-language"], "A11Y-020")
        self.check(changed(sample(), NAV, ' role="doc-toc"', ''), "A11Y-021")
        self.check(cases["base"])
        self.check(changed(sample(), NAV, 'role="doc-toc"', 'role="navigation"'), "A11Y-021")
        self.check(cases["low-contrast"])
        self.assertEqual(self.check(cases["no-alt"], "A11Y-001")["nError"], 1)
        self.assertEqual(self.check(cases["decorative"], "A11Y-003")["nReview"], 1)
        self.assertEqual(self.check(cases["described"], "A11Y-002")["nReview"], 1)
        self.assertEqual(self.check(cases["language"], "A11Y-004")["nError"], 1)
        self.assertEqual(self.check(cases["empty-heading"], "A11Y-007")["nWarning"], 1)
        self.check(cases["skipped-level"], "A11Y-006")
        self.check(cases["no-header"], "A11Y-008")
        self.check(cases["broken-aria"], "RSC-005")
        self.assertEqual(self.check(cases["no-hazard"], "A11Y-012")["nError"], 1)

    def test_missing_file(self):
        with tempfile.TemporaryDirectory() as temp:
            proc = subprocess.run([CLI, "--accessibility", Path(temp) / "gone.epub"], capture_output=True)
            self.assertEqual(proc.returncode, 2)
            self.assertNotIn(b"Human review", proc.stderr)

    def test_language_and_metadata(self):
        self.check(sample(v3=False))
        self.check(sample(v3=False, omit="accessMode"), "A11Y-010")
        self.check(sample(omit="accessibilityFeature"), "A11Y-011")
        self.assertEqual(self.check(sample(omit="accessibilitySummary"), "A11Y-014")["nWarning"], 1)
        self.check(sample(omit="accessModeSufficient"), "A11Y-013")
        self.check(changed(sample(), CHAPTER, 'lang="en" xml:lang', 'xml:lang'), "A11Y-005")
        self.check(changed(sample(), OPF, 'property="schema:accessMode"', 'refines="#uid" property="schema:accessMode"'),
                   "A11Y-010")
        b = changed(sample(), OPF, "<package ", '<package prefix="s: https://schema.org/" ')
        b[OPF] = b[OPF].replace("schema:", "s:")
        self.check(b)
        self.check(book(), "A11Y-010", "A11Y-011", "A11Y-012", "A11Y-013", "A11Y-014",
                   "A11Y-005", "A11Y-005", "A11Y-018", "A11Y-020", "A11Y-021")

    def test_hidden_and_alternative_names(self):
        image = '<img src="../dot.png" %s/>'
        for attrs in ('aria-hidden="true"', 'hidden=""'):
            self.check(sample(image % attrs))
            self.check(sample(f'<div {attrs}><h1></h1>{image % ""}</div>'))
        for attrs in ('aria-label="Dot"', 'aria-labelledby="start"', 'title="Dot"', 'alt="Dot"'):
            self.check(sample("<h1>" + (image % attrs) + "</h1>" + (image % attrs)), "A11Y-002")
        for attr in ('alt="Ornament"', 'title="Decoration"'):
            self.check(sample('<h1>' + (image % ('role="presentation" ' + attr)) + '</h1>'),
                       "A11Y-003", "A11Y-007")
        self.check(sample('<h1>' + (image % 'role="presentation" aria-label="One"') + '</h1>'), "A11Y-002")
        self.check(sample(image % 'role="presentation"'), "A11Y-003")
        self.check(sample(image % 'tabindex="0" role="presentation"'), "A11Y-001")
        self.check(sample(image % 'id="i" aria-labelledby="i"'), "A11Y-001")
        self.check(sample('<h1 id="h" aria-labelledby="h"></h1>'), "A11Y-007")
        self.check(sample('<h1 id="h" aria-labelledby="h">One</h1>'))
        self.check(sample('<h2 aria-level="0">Two</h2><h4>Four</h4>'), "RSC-005", "A11Y-006")
        self.check(sample(image % 'alt="   "'), "A11Y-001")
        self.check(sample('<p>' + (image % '') + '</p>', v3=False), "RSC-005")
        self.check(sample('<h1><span hidden="">One</span></h1>'), "A11Y-007")
        self.check(sample('<h1><span>One</span></h1><h2 aria-label="Two"></h2>'))
        self.check(sample('<h1>One</h1><h5 hidden="">Hidden</h5><h2>Two</h2>'))

    def test_aria_and_landmarks(self):
        self.check(sample('<h1>A</h1><div role="heading">B</div><h4>C</h4>'), "A11Y-016", "A11Y-006")
        self.check(sample('<div role="heading">One</div>'), "A11Y-016")
        self.check(sample('<div role="heading" aria-level="2">One</div>'))
        self.check(sample('<p id="i" aria-errormessage="start i">One</p>'), "A11Y-019")
        self.check(sample('<p id="i" aria-details="start i">One</p>'), "A11Y-019")
        self.check(sample('<p id="i" aria-labelledby="start i">One</p>'))
        self.check(sample('<div role="main">A</div><div role="main">B</div>'), "A11Y-015")
        self.check(sample('<div role="main">A</div><div role="main" hidden="">B</div>'))
        data = sample()
        data[NAV] = data[NAV].split('<nav epub:type="landmarks"')[0] + '</body></html>'
        self.check(data, "A11Y-018")

    def test_readable_content(self):
        for blank in ("&#160;", "&#x200B;", "&#x3000;", "&#x202f;"):
            with self.subTest(blank=blank):
                self.check(sample(f'<img src="../dot.png" alt="{blank}"/>'), "A11Y-001")
                self.check(sample(f'<h1>{blank}</h1>'), "A11Y-007")
                self.check(sample(f'<table><tr><th>{blank}</th></tr></table>'), "A11Y-017")
                for v3 in (True, False):
                    self.check(changed(sample(v3=v3), OPF, "none", blank), "A11Y-012")
        self.check(sample('<h1>文</h1><h2>عربي</h2>'))

    def test_svg_aria(self):
        graphic = ('<svg xmlns="http://www.w3.org/2000/svg" role="img" aria-labelledby="gone" '
                   'aria-activedescendant="a b"><title id="a">A</title><desc id="b">B</desc></svg>')
        data = changed(sample(graphic), OPF, 'id="ch"', 'id="ch" properties="svg"')
        self.check(data, "A11Y-009", "A11Y-019", "RSC-005")
        self.check(changed(changed(data, CHAPTER, '="gone"', '="a b"'), CHAPTER,
                           'aria-activedescendant="a b"', 'aria-activedescendant="a"'), "A11Y-009")

    def test_tables(self):
        inner = '<table><tr><th>Label</th><td>Value</td></tr></table>'
        self.check(sample('<table><tr><th></th><th></th></tr></table>'), "A11Y-017")
        self.check(sample(inner))
        self.check(sample(f'<table><tr><td>{inner}</td></tr></table>'), "A11Y-008")
        self.check(sample(f'<table role="presentation"><tr><td>{inner}</td></tr></table>'))
        self.check(sample('<table><tr><th></th><td>Value</td></tr></table>'), "A11Y-017")
        self.check(sample('<table><tr><td role="columnheader">Key</td><td>Value</td></tr></table>'))

    def test_review_cap_still_shows_errors(self):
        data = sample('<table><tr><th></th></tr></table>' * 1005 + '<img src="../dot.png"/>' * 5)
        result = self.report(data, "--accessibility")
        self.assertEqual(len(result["messages"]), 1000)
        self.assertTrue(result["checker"]["messagesTruncated"])
        self.assertEqual(result["checker"]["nAccessibilityError"], 5)
        self.assertEqual(result["checker"]["nReview"], 1005)
        self.assertEqual(sum(item["ID"] == "A11Y-001" for item in result["messages"]), 5)

    def test_truncation_evicts_lowest_priority_first(self):
        prefix = '<table><tr><th></th></tr></table>' * 999
        for tail, expect in [
            ('<h1></h1><img src="../dot.png"/>', ["WARNING", "ERROR"]),
            ('<img src="../dot.png"/></broken>', ["ERROR", "FATAL"]),
        ]:
            result = self.report(sample(prefix + tail), "--accessibility")
            self.assertEqual(result["checker"]["nReview"], 999)
            self.assertCountEqual([m["severity"] for m in result["messages"] if m["severity"] != "REVIEW"],
                                  expect)


if __name__ == "__main__":
    unittest.main()
