"""Unpacked books, borrowed buffers, graph ownership and ZIP separation."""
import ctypes as c
import json
import os
import subprocess
import sys
import unittest
from io import BytesIO
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZIP_STORED, ZipFile

from books import CHAPTER, CONTROL, NAV, OPF, STYLE, book, changed, novel, pack
from loose import Entry, sources, write
from session import (bind, cache_hits, check_ex, ptr, report_free, report_json,
                     session_free, session_new, status)

cli = Path(sys.argv.pop(1)).resolve()


resources = bind("validate_resources", ptr, ptr, c.POINTER(Entry), c.c_size_t, c.c_uint32)
directory = bind("validate_directory", ptr, ptr, c.c_char_p, c.c_uint32)
count = bind("dependency_count", c.c_size_t, ptr)
truncated = bind("dependencies_truncated", c.c_int, ptr)
edge = bind("dependency", c.c_int, ptr, c.c_size_t, c.POINTER(c.c_char_p), c.POINTER(c.c_char_p))


class Totals(c.Structure):
    _fields_ = [(name, c.c_uint64) for name in (
        "nFatal", "nError", "nWarning", "nReview", "nAccessibilityError", "nAccessibilityWarning"
    )] + [("messagesTruncated", c.c_uint32)]


totals = bind("get_totals", c.c_int, ptr, c.POINTER(Totals), c.c_size_t)
complete = bind("complete", c.c_int, ptr)
state = bind("check_state", c.c_char_p, ptr, c.c_char_p)


def links(report):
    deps = report["dependencies"]
    return [(deps["paths"][a], deps["paths"][b]) for a, b in deps["links"]]


class EditorTest(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.draft = self.root / "Édition 文"
        self.path = str(self.draft).encode()
        self.session = session_new()
        self.assertTrue(self.session)
        self.addCleanup(session_free, self.session)

    def read(self, result, expected=None, hits=None):
        self.assertTrue(result)
        try:
            # The C accessors work before any JSON is allocated.
            counts = Totals()
            self.assertEqual(totals(result, c.byref(counts), c.sizeof(counts)), 1)
            report = json.loads(report_json(result))
            for key, _ in Totals._fields_:
                self.assertEqual(getattr(counts, key), report["checker"].get(key, 0))
            outcome = report["validation"]
            self.assertEqual(outcome["status"], status(result))
            self.assertEqual(outcome["complete"], bool(complete(result)))
            for key, val in outcome["checks"].items():
                self.assertEqual(state(result, key.encode()), val.encode())
            if expected is not None:
                self.assertEqual(status(result), expected, report["messages"][:2])
            if hits is not None:
                self.assertEqual(cache_hits(result), hits)
            self.assertEqual(bool(truncated(result)), report.get("dependencies", {}).get("truncated", False))
            if "dependencies" in report:
                actual = []
                a, b = c.c_char_p(), c.c_char_p()
                for i in range(count(result)):
                    self.assertEqual(edge(result, i, c.byref(a), c.byref(b)), 1)
                    actual.append((a.value.decode(), b.value.decode()))
                self.assertFalse(edge(result, len(actual), c.byref(a), c.byref(b)))
                self.assertFalse(edge(result, 0, None, c.byref(b)))
                self.assertEqual(len(set(actual)), len(actual))
                self.assertEqual(links(report), actual)
            else:
                self.assertEqual(count(result), 0)
            return report
        finally:
            report_free(result)

    def check(self, data, flags=4, **kwargs):
        rows = sources(data)
        return self.read(resources(self.session, rows, len(rows), flags), **kwargs)

    def test_all_inputs(self):
        for base in (book(), book(False)):
            for data in (base, changed(base, CHAPTER, 'id="start"', 'id="other"')):
                data = changed(data, CHAPTER, "One. ", "João. 文本. " * 40000)
                write(self.draft, data)
                encoded = pack(data)
                for flags in (0, 1, 3, 4, 7, 6, 5, 2, 4):
                    archive = self.read(check_ex(None, encoded, len(encoded), flags))
                    for name, result in [
                        ("resources", self.check(dict(reversed(data.items())), flags)),
                        ("directory", self.read(directory(self.session, self.path, flags))),
                    ]:
                        self.assertEqual(result["checker"].pop("input"), name)
                        self.assertIs(result["checker"].pop("archiveChecked"), False)
                        coverage = result["validation"]["checks"]
                        self.assertEqual(coverage["archive"], "notApplicable")
                        self.assertEqual(archive["validation"]["checks"]["archive"], "complete")
                        coverage["archive"] = "complete"
                        self.assertEqual(archive, result)
                for name in data:
                    (self.draft / name).unlink()

    def test_graph_survives_close(self):
        data = book()
        del data["mimetype"]
        rows = sources(data)
        session = session_new()
        result = resources(session, rows, len(rows), 4)
        del rows, data
        session_free(session)
        report = self.read(result, 0)
        self.assertEqual(set(links(report)), {(CONTROL, OPF), (OPF, CHAPTER), (OPF, NAV),
                                               (OPF, STYLE), (NAV, CHAPTER), (CHAPTER, STYLE)})
        self.assertEqual(count(None), 0)
        self.assertFalse(truncated(None))
        self.assertNotIn("truncated", report["dependencies"])

    def test_normalized_graph_and_metadata_links(self):
        decomposed = "EPUB/e\u0301dition.opf"
        canonical = "EPUB/édition.opf"
        data = changed(book(), CONTROL, OPF, decomposed)
        data[decomposed] = data.pop(OPF)
        data = changed(data, CHAPTER, "</head>", '<link rel="next" href="../nav.xhtml"/></head>')
        data = changed(data, decomposed, "</package>",
                       '<collection role="https://example.org/collection">'
                       '<link href="missing.xhtml"/><link href="https://example.org/book"/>'
                       '</collection></package>')
        raw = pack(data)
        for result in (self.check(data, expected=0), self.read(check_ex(None, raw, len(raw), 4), 0)):
            self.assertIn((CONTROL, canonical), links(result))
            self.assertIn((canonical, CHAPTER), links(result))
            self.assertIn((canonical, "EPUB/missing.xhtml"), links(result))
            self.assertIn((CHAPTER, NAV), links(result))
            self.assertNotIn(decomposed, result["dependencies"]["paths"])
            self.assertFalse(any("example.org" in s for s in result["dependencies"]["paths"]))

    def test_cached_referrers(self):
        original, edit = novel(40, 1)
        target, prev = "EPUB/text/chapter-37.xhtml", "EPUB/text/chapter-36.xhtml"
        self.check(original, expected=0, hits=0)
        self.check(edit, expected=0, hits=41)
        broken = changed(edit, target, 'id="start"', 'id="moved"')
        result = self.check(broken, expected=1, hits=41)
        rows = sources(broken)
        self.assertEqual(result, self.read(resources(None, rows, len(rows), 4)))
        self.assertEqual({m["locations"][0]["path"] for m in result["messages"]
                          if m["ID"] == "RSC-012"}, {prev, NAV})
        self.assertEqual({a for a, b in links(result) if b == target}, {prev, OPF, NAV})
        self.check(edit, expected=0, hits=41)

    def test_graph_missing_and_remote(self):
        data = changed(book(), CHAPTER, "</p>", '<a href="https://example.org/">Offsite</a>'
                       '<a href="#start">Same</a><a href="../missing.xhtml#x">A</a>'
                       '<a href="../missing.xhtml#y">B</a></p>')
        data[STYLE] = 'p {background: url("art.png")}'
        data = changed(data, OPF, "</metadata>", '<link rel="record" href="https://example.org/record.xml"'
                       ' media-type="application/xml"/></metadata>')
        report = self.check(data, expected=1)
        self.assertIn((STYLE, "EPUB/art.png"), links(report))
        self.assertIn((CHAPTER, "EPUB/missing.xhtml"), links(report))
        self.assertNotIn((CHAPTER, CHAPTER), links(report))
        self.assertFalse(any("example.org" in s for s in report["dependencies"]["paths"]))

    def test_binary_headers_and_final_archive(self):
        from a11y_samples import sample
        data = sample('<h1>One</h1><img src="../dot.png" alt="A dot"/>')
        name = "EPUB/dot.png"
        data[name] += bytes(2 * 1024 * 1024)
        report = self.match_inputs(data)
        self.assertFalse(any(m["ID"] == "MED-004" for m in report["messages"]))
        # The bytes after the header still matter to the CRC check at export.
        buf = BytesIO()
        with ZipFile(buf, "w", ZIP_STORED) as z:
            for path, body in data.items():
                z.writestr(path, body)
        raw = bytearray(buf.getvalue())
        raw[raw.index(data[name][:20]) + 1000000] ^= 0x01
        report = self.read(check_ex(self.session, bytes(raw), len(raw), 4), 1)
        self.assertIn("PKG-004", {m["ID"] for m in report["messages"]})
        data[name] = b"bad" + data[name][3:]
        report = self.match_inputs(data)
        self.assertIn("MED-004", {m["ID"] for m in report["messages"]})

    def test_xml_chunk_boundaries(self):
        # Place a type value across a 64 KiB file read, under two rootfiles.
        data = changed(book(), CONTROL, "</rootfiles>",
                       '<rootfile full-path="EPUB/other.opf" media-type="application/oebps-package+xml"/>'
                       '</rootfiles>')
        data["EPUB/other.opf"] = data[OPF]
        head = ('<metadata xmlns="http://www.idpf.org/2013/metadata" unique-identifier="id"'
                ' xmlns:dc="http://purl.org/dc/elements/1.1/">'
                '<dc:identifier id="id">a</dc:identifier><meta property="dcterms:modified">'
                '2026-01-01T00:00:00Z</meta><!--')
        mid = "--><dc:type>"
        prefix = head + "x" * (65526 - len(head + mid)) + mid
        for value, expected in (("edupub", 2), ("edupub" + " " * 200 + "x", 0), ("edu pub", 0)):
            data["META-INF/metadata.xml"] = prefix + " " * 125 + value + "</dc:type></metadata>"
            report = self.match_inputs(data)
            self.assertEqual(sum("EDUPUB type" in m["message"] for m in report["messages"]), expected)
        del data["EPUB/other.opf"], data["META-INF/metadata.xml"]
        (self.draft / "EPUB/other.opf").unlink()
        (self.draft / "META-INF/metadata.xml").unlink()
        report = self.match_inputs(changed(book(), OPF, "<manifest>", "<manifest>" + "x" * 131072))
        self.assertEqual([m["ID"] for m in report["messages"]], ["RSC-005"])

    def match_inputs(self, data):
        write(self.draft, data)
        expected = self.check(data)
        report = self.read(directory(None, self.path, 4))
        self.assertEqual(report["messages"], expected["messages"])
        self.assertEqual(report["dependencies"], expected["dependencies"])
        buf = BytesIO()
        with ZipFile(buf, "w", ZIP_STORED) as archive:
            for name, body in data.items():
                archive.writestr(name, body)
        for raw in (buf.getvalue(), pack(data)):
            report = self.read(check_ex(None, raw, len(raw), 4))
            self.assertEqual(report["messages"], expected["messages"])
            self.assertEqual(report["dependencies"], expected["dependencies"])
        return expected

    def test_zip_checks_cannot_be_cached_away(self):
        data = book()
        self.check(data, expected=0)
        stream = BytesIO()
        with ZipFile(stream, "w", ZIP_STORED) as z:
            for name, value in data.items():
                z.writestr(name, value)
        encoded = bytearray(stream.getvalue())
        # A stored file with a forged zero CRC has the exact same bytes,
        # size and method as the loose buffer just cached above.
        for start, fixed, crc in ((0, 30, 14), (encoded.index(b"PK\x01\x02"), 46, 16)):
            at = encoded.index(CHAPTER.encode(), start) - fixed + crc
            encoded[at:at + 4] = bytes(4)
        raw = bytes(encoded)
        self.assertEqual(self.read(check_ex(None, raw, len(raw), 4), 1),
                         self.read(check_ex(self.session, raw, len(raw), 4), 1, 0))

    def test_bad_inputs(self):
        self.read(directory(None, None, 0), 2)
        self.read(directory(None, self.path, 0), 2)
        self.read(resources(None, None, 0, 0), 1)
        self.read(resources(None, None, 1, 0), 2)
        self.read(resources(None, None, 0, 8), 2)
        for entry, expected in [(Entry(None, b"x", 1), 2), (Entry(b"a", None, 1), 2),
                                (Entry(b"a", None, 0), 1), (Entry(b"a", b"x", 2**29), 1)]:
            self.read(resources(None, c.byref(entry), 1, 0), expected)
        for path in ("/root", "../path", "dir//x", "a/../x", "a\\b", b"\xff"):
            self.check({**book(), path: b""}, expected=1)
        for first, second in (("a", "A"), ("é", "e\u0301"), ("a", "a")):
            rows = (Entry * 2)(Entry(first.encode(), b"", 0), Entry(second.encode(), b"", 0))
            report = self.read(resources(None, rows, 2, 4), 1)
            self.assertIn("OPF-060", {m["ID"] for m in report["messages"]})
            self.assertIs(report["dependencies"]["truncated"], True)
        self.check({**book(), "mimetype": b"application/epub+zip\n"}, expected=1)

    def run_cli(self, *args, expected=0, cwd=None):
        p = subprocess.run([cli, "--directory", *args], capture_output=True, timeout=10, cwd=cwd)
        self.assertEqual(p.returncode, expected, p.stderr[:200])
        return p

    def test_cli(self):
        original = book()
        write(self.draft, original)
        self.assertIn(b"Check ZIP integrity", self.run_cli(".", cwd=self.draft).stdout)
        self.run_cli("--dependencies", self.draft, expected=2)
        command = ["--incremental", "--stats", "--dependencies", "--json", "-", self.draft, self.draft]
        p = self.run_cli(*command)
        self.assertIn(b"reused=3", p.stderr)
        self.assertEqual([json.loads(line) for line in p.stdout.splitlines()],
                         [self.read(directory(None, self.path, 4))] * 2)
        self.run_cli("--json", self.root / "draft.json", self.draft)
        for dest in (self.draft / OPF, self.draft / "report.json", self.draft / NAV):
            self.run_cli("--json", dest, self.draft, expected=2)
        self.assertFalse((self.draft / "report.json").exists())
        self.assertEqual((self.draft / OPF).read_text(), original[OPF])
        os.link(self.draft / NAV, self.root / "alias")
        self.run_cli("--json", self.root / "alias", self.draft, expected=2)
        self.assertEqual((self.draft / NAV).read_text(), original[NAV])
        self.run_cli(self.draft, expected=2)
        (self.root / "alias").unlink()
        out = self.root / "another.json"
        p = self.run_cli("--json", out, self.draft, self.root / "no-such", expected=2)
        self.assertIn(b"LINT-002", p.stderr)
        first, second = map(json.loads, out.read_bytes().splitlines())
        self.assertFalse(first["messages"])
        self.assertEqual(second["messages"][0]["ID"], "LINT-002")
        p = self.run_cli("--json", self.root / "none" / "report.json", self.draft, expected=2)
        self.assertIn(b"report", p.stderr.lower())

    @unittest.skipIf(os.name == "nt", "creating symlinks can require additional privileges on Windows")
    def test_links_and_special_files(self):
        write(self.draft, book())
        alias = self.root / "alias"
        alias.symlink_to(self.draft)
        self.run_cli("--json", alias / NAV, self.draft, expected=2)
        self.run_cli(str(alias) + "/", expected=2)
        member = self.draft / "link"
        member.symlink_to(self.root)
        self.run_cli(self.draft, expected=2)
        member.unlink()
        target = self.root / "dangling"
        target.symlink_to(self.draft / "new.json")
        self.run_cli("--json", target, self.draft, expected=2)
        os.mkfifo(member)
        self.run_cli(self.draft, expected=2)


if __name__ == "__main__":
    unittest.main()
