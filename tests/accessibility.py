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
        self.check(sample(image % 'role="presentation"'), "A11Y-003")
        self.check(sample(image % 'alt="   "'), "A11Y-001")
        self.check(sample('<p>' + (image % '') + '</p>', v3=False), "RSC-005")
        self.check(sample('<h1><span hidden="">One</span></h1>'), "A11Y-007")
        self.check(sample('<h1><span>One</span></h1><h2 aria-label="Two"></h2>'))
        self.check(sample('<h1>One</h1><h5 hidden="">Hidden</h5><h2>Two</h2>'))

    def test_aria_and_landmarks(self):
        self.check(sample('<div role="heading">One</div>'), "A11Y-016")
        self.check(sample('<div role="heading" aria-level="2">One</div>'))
        self.check(sample('<p id="i" aria-errormessage="start i">One</p>'), "A11Y-019")
        self.check(sample('<p id="i" aria-labelledby="start i">One</p>'))
        self.check(sample('<div role="main">A</div><div role="main">B</div>'), "A11Y-015")
        self.check(sample('<div role="main">A</div><div role="main" hidden="">B</div>'))
        data = sample()
        data[NAV] = data[NAV].split('<nav epub:type="landmarks"')[0] + '</body></html>'
        self.check(data, "A11Y-018")

    def test_tables(self):
        inner = '<table><tr><th>Label</th><td>Value</td></tr></table>'
        self.check(sample(inner))
        self.check(sample(f'<table><tr><td>{inner}</td></tr></table>'), "A11Y-008")
        self.check(sample(f'<table role="presentation"><tr><td>{inner}</td></tr></table>'))
        self.check(sample('<table><tr><th></th><td>Value</td></tr></table>'), "A11Y-017")
        self.check(sample('<table><tr><td role="columnheader">Key</td><td>Value</td></tr></table>'))

    def test_review_cap_still_shows_errors(self):
        data = sample('<table><tr>' + '<th></th>' * 1005 + '</tr></table>' + '<img src="../dot.png"/>' * 5)
        result = self.report(data, "--accessibility")
        self.assertEqual(len(result["messages"]), 1000)
        self.assertTrue(result["checker"]["messagesTruncated"])
        self.assertEqual(result["checker"]["nReview"], 1005)
        self.assertEqual(sum(item["ID"] == "A11Y-001" for item in result["messages"]), 5)


if __name__ == "__main__":
    unittest.main()
