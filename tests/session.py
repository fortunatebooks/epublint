"""Exercise the public ABI from a non-C++ calling convention."""
import ctypes as c
import json
import sys
import unittest
from pathlib import Path
from io import BytesIO
import random
from zipfile import ZipFile

from books import CHAPTER, NAV, OPF, STYLE, book, changed, pack

lib = c.CDLL(str(Path(sys.argv.pop(1)).resolve()))


def bind(name, returns, *args):
    fn = getattr(lib, "epublint_" + name)
    fn.argtypes = args
    fn.restype = returns
    return fn


ptr = c.c_void_p
session_new = bind("session_new", ptr)
session_reset = bind("session_reset", None, ptr)
session_free = bind("session_free", None, ptr)
check = bind("validate_bytes", ptr, ptr, ptr, c.c_size_t)
check_ex = bind("validate_bytes_ex", ptr, ptr, ptr, c.c_size_t, c.c_uint32)
report_json = bind("json", c.c_char_p, ptr)
report_free = bind("report_free", None, ptr)
cache_hits = bind("cache_hits", c.c_uint32, ptr)
status = bind("status", c.c_int, ptr)


class SessionTest(unittest.TestCase):
    def setUp(self):
        self.session = session_new()
        self.assertTrue(self.session)
        self.addCleanup(session_free, self.session)

    def validate(self, data, expected, hits):
        encoded = pack(data)
        reports = []
        for session in (None, self.session):
            handle = check(session, encoded, len(encoded))
            self.assertTrue(handle)
            try:
                self.assertEqual(cache_hits(handle), hits if session else 0)
                self.assertEqual(status(handle), expected)
                reports.append(report_json(handle))
            finally:
                report_free(handle)
        self.assertEqual(*reports)
        return {m["ID"] for m in json.loads(reports[0])["messages"]}

    def test_early_stop_clears_the_session(self):
        deep = pack(changed(book(), CHAPTER, "</body>", "<div>" * 256 + "</div>" * 256 + "</body>"))
        for data, code in [(b"", "PKG-008"), (b"x" * 70, "PKG-008"), (deep, "LINT-001")]:
            self.validate(book(), 0, 3 if data != b"" else 0)
            handle = check_ex(self.session, data, len(data), 4)
            try:
                self.assertEqual(status(handle), 1)
                r = json.loads(report_json(handle))
                self.assertTrue(r["dependencies"]["truncated"])
                self.assertIn(code, {m["ID"] for m in r["messages"]})
            finally:
                report_free(handle)
            self.assertEqual(self.validate(book(), 0, 0), set())

    def test_large_chapter_split_inside_id(self):
        # The first byte of the Japanese character ends a 64 KiB block.
        # A small compressed chapter can take the stream and cache paths.
        data = book()
        start = data[CHAPTER].index('<p id="start">')
        position = len((data[CHAPTER][:start] + '<p id="').encode())
        gap = " " * (17 * 65536 - position - 1)
        chapter = data[CHAPTER].replace('<p id="start">', gap + '<p id="海">')
        chapter = chapter.replace("</body>", '<a href="#海">Home</a></body>')
        self.assertEqual(chapter.encode().index("海".encode()) % 65536, 65535)
        valid = changed({**data, CHAPTER: chapter}, NAV, "#start", "#海")
        self.assertEqual(self.validate(valid, 0, 0), set())
        self.assertEqual(self.validate(valid, 0, 3), set())
        edited = changed(valid, CHAPTER, 'id="海"', 'id="港"')
        self.assertEqual(self.validate(edited, 1, 2), {"RSC-012"})
        self.assertEqual(self.validate(valid, 0, 2), set())

        # A larger packed representation uses the zlib reader even on a
        # bundled build. The compressed chapter is still eligible for caching.
        tail = random.Random(31).randbytes(300000).hex()
        dense = changed(valid, CHAPTER, '</body>', '<p>' + tail + '</p></body>')
        with ZipFile(BytesIO(pack(dense))) as archive:
            self.assertGreater(archive.getinfo(CHAPTER).file_size, 1024 * 1024)
            packed_size = archive.getinfo(CHAPTER).compress_size
        self.assertTrue(256 * 1024 < packed_size <= 512 * 1024)
        self.assertEqual(self.validate(dense, 0, 2), set())
        self.assertEqual(self.validate(dense, 0, 3), set())
        edited = changed(dense, CHAPTER, 'id="海"', 'id="港"')
        self.assertEqual(self.validate(edited, 1, 2), {"RSC-012"})
        self.assertEqual(self.validate(dense, 0, 2), set())

    def test_large_xml_can_stop_and_reset(self):
        # A limit reached inside a delivery callback must reach the caller
        # with its original diagnostic. Do not retry or cache the partial XML.
        prefix = '<p>sample</p>\n' * 90000
        markup = prefix + '<a href="' + 'x' * 8193 + '"/>'
        data = changed(book(), CHAPTER, '<body>', '<body>' + markup)
        self.assertEqual(self.validate(data, 1, 0), {"LINT-001"})
        self.assertEqual(self.validate(book(), 0, 0), set())

    def test_changed_chapter_can_exhaust_budget_in_cached_navigation(self):
        # The navigation document fits on its own. After the edit only the
        # first part fits. A warm check must stop at the same link as a cold one.
        links = '<li><a href="text/chapter.xhtml#start">One</a></li>\n'
        data = changed(book(), NAV, "</ol>", links * 200 + "</ol>")
        self.assertEqual(self.validate(data, 0, 0), set())
        edited = changed(data, CHAPTER, "</body>", '<a href="#start"/>' * 499900 + "</body>")
        packed = pack(edited)
        reports = []
        for session in (self.session, None):
            handle = check(session, packed, len(packed))
            self.assertTrue(handle)
            try:
                self.assertEqual(status(handle), 1)
                # Only the stylesheet fits and is unchanged.
                self.assertEqual(cache_hits(handle), 1 if session else 0)
                reports.append(report_json(handle))
            finally:
                report_free(handle)
        self.assertEqual(*reports)
        issue = json.loads(reports[0])["messages"][-1]
        self.assertEqual(issue["ID"], "LINT-001")
        location = issue["locations"][0]
        self.assertEqual(location["path"], NAV)
        self.assertGreater(location["line"], 3)
        self.assertEqual(self.validate(data, 0, 0), set())

    def test_region_rules_follow_the_manifest(self):
        plain = changed(book(), CHAPTER, "</body>", '<nav epub:type="region-based"/></body>')
        as_data = changed(plain, OPF, 'id="ch"', 'id="ch" properties="data-nav"')
        self.assertEqual(self.validate(plain, 1, 0), {"HTM-052"})
        self.assertIn("RSC-005", self.validate(as_data, 1, 2))
        self.assertEqual(self.validate(plain, 1, 2), {"HTM-052"})

    def test_excerpt_consent_is_per_call(self):
        data = pack(changed(book(), NAV, "#start", "#strat"))
        for flags, hits in [(0, 0), (1, 3), (0, 3)]:
            report = check_ex(self.session, data, len(data), flags)
            try:
                self.assertEqual(status(report), 1)
                self.assertEqual(cache_hits(report), hits)
                issue = json.loads(report_json(report))["messages"][0]
                self.assertEqual(issue["suggestion"], "start")
                self.assertEqual("excerpt" in issue["locations"][0], bool(flags))
            finally:
                report_free(report)

    def test_audit_cache_and_flag_changes(self):
        from a11y_samples import sample
        for book_data in (sample(), sample('<img src="../dot.png"/>'), book()):
            data = pack(book_data)
            for flags in (0, 2, 3, 0, 3, 2, 1):
                reports = []
                for session in (self.session, None):
                    result = check_ex(session, data, len(data), flags)
                    try:
                        self.assertTrue(result)
                        reports.append((status(result), report_json(result)))
                    finally:
                        report_free(result)
                self.assertEqual(*reports)
                self.assertEqual(bool(flags & 2), "accessibility" in json.loads(reports[0][1])["checker"])

    def test_changes_and_removals(self):
        original = book()
        self.validate(original, 0, 0)
        self.validate(original, 0, 3)
        # Navigation page is cached but its link no longer resolves.
        edit = changed(original, CHAPTER, "start", "renamed")
        self.assertIn("RSC-012", self.validate(edit, 1, 2))
        edit = changed(edit, NAV, "start", "renamed")
        self.validate(edit, 0, 2)
        edit = changed(edit, OPF, 'properties="nav"', '')
        self.assertIn("RSC-005", self.validate(edit, 1, 2))
        del edit[STYLE]
        self.assertIn("RSC-001", self.validate(edit, 1, 2))
        session_reset(self.session)
        self.validate(original, 0, 0)

    def test_cache_does_not_trust_crc(self):
        data = pack(book())
        r = check(self.session, data, len(data))
        self.assertEqual(status(r), 0)
        report_free(r)
        offset = data.index(CHAPTER.encode()) + len(CHAPTER)
        corrupt = data[:offset] + bytes([data[offset] ^ 16]) + data[offset + 1:]
        r = check(self.session, corrupt, len(corrupt))
        self.assertEqual(status(r), 1)
        report_free(r)


if __name__ == "__main__":
    unittest.main()
