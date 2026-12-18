import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from versions import examples as version_examples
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

    def test_link_guidance(self):
        data = changed(book(), NAV, "#start", "#strat")
        data = changed(data, CHAPTER, "../style.css", "../Style.css")
        self.path.write_bytes(pack(data))
        raw = self.run_cli("--json", "-", self.path, status=1).stdout
        self.assertNotIn(b'"excerpt"', raw)
        items = {i["ID"]: i for i in json.loads(raw)["messages"]}
        self.assertEqual(items["RSC-012"]["targetId"], "strat")
        self.assertEqual(items["RSC-012"]["targetPath"], CHAPTER)
        self.assertEqual(items["RSC-012"]["suggestion"], "start")
        self.assertEqual(items["RSC-007"]["suggestion"], STYLE)
        self.assertTrue(items["RSC-007"]["reference"].startswith("https://www.w3.org/"))
        self.assertIn("path", items["RSC-007"]["help"])
        self.assertIn(b"Possible ID", self.run_cli(self.path, status=1).stdout)

        for key in ("stark", "unrelated"):
            ambiguous = changed(book(), CHAPTER, "</body>", '<p id="stars">B</p></body>')
            issue = self.check(changed(ambiguous, NAV, "#start", "#" + key), "RSC-012")
            self.assertNotIn("suggestion", issue)

    def test_excerpts_require_consent(self):
        text = 'Only visible with consent'
        line = '<p>' + '本' * 250 + '<a href="#strat">' + text + '</a></p>'
        data = changed(book(), CHAPTER, '</body>', '\r\n' + line + '\r</body>')
        self.path.write_bytes(pack(data))
        raw = self.run_cli("--json", "-", self.path, status=1).stdout
        self.assertNotIn(text.encode(), raw)
        details = self.run_cli("--excerpts", "--json", "-", self.path, status=1).stdout
        message = json.loads(details)["messages"][0]
        snippet = message["locations"][0].pop("excerpt")
        self.assertIn(text, snippet)
        self.assertLessEqual(len(snippet.encode()), 246)
        self.assertEqual(message, json.loads(raw)["messages"][0])
        self.assertIn(text.encode(), self.run_cli("--excerpts", self.path, status=1).stdout)

    def test_suggestions_per_rendition(self):
        ids = ''.join(f'<span id="name{i}"/>' for i in range(900))
        links = '<a href="#strat">Link</a>' * 80 + '<a href="#endd" id="end">End</a>'
        d = changed(book(), CHAPTER, "</body>", "<p>" + ids + links + "</p></body>")
        self.path.write_bytes(pack(d))
        raw = self.run_cli("--incremental", "--json", "-", self.path, self.path, status=1).stdout
        first, second = raw.splitlines()
        self.assertEqual(first, second)
        messages = json.loads(first)["messages"]
        self.assertEqual([m.get("suggestion") for m in messages], ["start"] * 80 + ["end"])

    def test_suggestion_candidates(self):
        d = changed(book(), CHAPTER, '</body>', '<p id="char png"><a href="#charpng">A</a></p></body>')
        self.assertNotIn("suggestion", self.check(d, "RSC-012"))
        d = changed(book(), CHAPTER, '../style.css', '../folder')
        d = changed(d, OPF, '</manifest>',
                    '<item id="folder" href="folder/" media-type="text/css"/></manifest>')
        d["EPUB/folder/"] = b""
        self.assertNotIn("suggestion", self.check(d, "RSC-007"))
        for path in ("caf%E9.xhtml", "bad%00.xhtml", "text/chapter.xhtml#%FF"):
            d = changed(book(), NAV, "text/chapter.xhtml#start", path)
            self.assertNotIn("targetPath", self.check(d, "RSC-020"))
        encryption = ('<encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" '
                      'xmlns:e="http://www.w3.org/2001/04/xmlenc#"><e:EncryptedData>'
                      '<e:CipherData><e:CipherReference URI="EPUB/missing.otf"/></e:CipherData>'
                      '</e:EncryptedData></encryption>')
        m = self.check({**book(), "META-INF/encryption.xml": encryption}, "RSC-007")
        self.assertIn("archive root", m["help"])

        # Keep these diagnostics in the same order across standard libraries.
        line = '<e:CipherData><e:CipherReference URI="EPUB/missing.otf"/></e:CipherData>'
        many = "".join(line.replace("missing", key) for key in ("zebra", "alpha", "middle"))
        data = {**book(), "META-INF/encryption.xml": encryption.replace(line, many)}
        errors = [m["message"] for m in self.all_findings(data) if m["ID"] == "RSC-007"]
        self.assertEqual(len(errors), 3)
        self.assertEqual(errors, sorted(errors))

    def test_short_excerpt_preserves_line(self):
        line = '\t\t<p>' + 'x' * 110 + '<a href="#strat">Link</a></p>'
        data = changed(book(), CHAPTER, '</body>', '\n' + line + '\n</body>')
        self.path.write_bytes(pack(data))
        report = json.loads(self.run_cli("--excerpts", "--json", "-", self.path, status=1).stdout)
        self.assertEqual(report["messages"][0]["locations"][0]["excerpt"], line)
        self.assertIn("|   <p>", self.run_cli("--excerpts", self.path, status=1).stdout.decode())

    def test_excerpt_locations_and_limits(self):
        d = {**book(), STYLE: 'p{color:red}\fp{background:url(nope.png)}\n/* unrelated */'}
        self.path.write_bytes(pack(d))
        report = json.loads(self.run_cli("--excerpts", "--json", "-", self.path, status=1).stdout)
        loc = report["messages"][0]["locations"][0]
        self.assertEqual((loc["line"], loc["excerpt"]), (2, 'p{background:url(nope.png)}'))
        from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED
        d = changed(book(), NAV, '#start', '#strat')
        for size, level in [(2 * 1024**2, 0), (2 * 1024**2 + 1, 6)]:
            with ZipFile(self.path, "w", ZIP_DEFLATED, compresslevel=level) as z:
                for name, data in d.items():
                    if name == NAV:
                        data += ' ' * (size - len(data.encode()))
                    z.writestr(name, data, ZIP_STORED if name == "mimetype" else ZIP_DEFLATED)
            raw = self.run_cli("--excerpts", "--json", "-", self.path, status=1).stdout
            self.assertIn(b'RSC-012', raw)
            self.assertNotIn(b'"excerpt"', raw)

    def test_directional_controls(self):
        data = changed(book(), CHAPTER, '</body>',
                       '<p id="a\u202egnp.exe">عربي\u2028</p><a href="#a%E2%80%AFgnp.exe">Link</a></body>')
        self.path.write_bytes(pack(data))
        human = self.run_cli("--excerpts", self.path, status=1).stdout.decode()
        self.assertIn("عربي", human)
        self.assertIn(r"\u202E", human)
        self.assertIn(r"\u2028", human)
        self.assertNotIn("\u202e", human)
        self.assertEqual(self.check(data, "RSC-012")["suggestion"], "a\u202egnp.exe")

    def test_unresolved_manifest_paths(self):
        data = changed(book(), OPF, 'href="text/chapter.xhtml"', 'href="../../a.xhtml"')
        data = changed(data, OPF, 'href="nav.xhtml"', 'href="../../b.xhtml"')
        self.path.write_bytes(pack(data))
        report = json.loads(self.run_cli(self.path, "--json", "-", "--quiet", status=1).stdout)
        codes = [message["ID"] for message in report["messages"]]
        self.assertEqual(codes.count("RSC-026"), 2)
        self.assertNotIn("OPF-074", codes)
        self.assertNotIn("RSC-006", codes)

    def test_valid_and_zip64(self):
        for v3 in (False, True):
            self.check(book(v3))
            self.check(pack(book(v3), force_zip64=True))

    def test_container(self):
        d = book()
        self.check(b"bad", "PKG-003")
        self.check(pack(d)[:-10], "PKG-008")
        self.check(b"unsupported file" * 3, "PKG-004")
        self.check({**d, "empty/": b""}, "PKG-014", warning=True)
        self.check({**d, "EPUB/": b"", "EPUB/text/": b""})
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

    def test_attribute_placement_in_control_documents(self):
        for v3 in (False, True):
            d = book(v3)
            for element in ("package", "manifest", "item", "spine", "itemref", "dc:title"):
                with self.subTest(epub3=v3, element=element):
                    bad = changed(d, OPF, "<" + element, "<" + element + ' colspan="3"')
                    issue = self.check(bad, "RSC-005")
                    self.assertEqual(issue["locations"][0]["path"], OPF)
            self.check(changed(d, CONTROL, '<rootfile ', '<rootfile linear="no" '), "RSC-005")
            self.check(changed(d, CONTROL, "</rootfiles>", "<item/></rootfiles>"), "RSC-005")
            self.check(changed(d, OPF, '<itemref ', '<itemref href="text/chapter.xhtml" '), "RSC-005")
        self.check(changed(book(False), OPF, '<itemref ', '<itemref properties="page-spread-left" '), "RSC-005")
        self.check(changed(book(), OPF, '<itemref ', '<itemref properties="page-spread-left" '))
        self.check(changed(book(), OPF, '<item ', '<item required-namespace="urn:test" '), "RSC-005")
        self.check(changed(book(), OPF, '<dc:title>', '<dc:title dir="ltr" xml:lang="en">'))

    def test_document_summary_limits(self):
        large = "x" * 8193
        for markup in (f'<base href="{large}"/>', f'<meta name="viewport" content="{large}"/>'):
            self.check(changed(book(), CHAPTER, "</head>", markup + "</head>"), "LINT-001")
        self.check(changed(book(False), "EPUB/toc.ncx", 'content="example"', f'content="{large}"'), "LINT-001")

    def test_limit_locations(self):
        for path, sample, expected_line in [
                (STYLE, "p {}\n" + "@media all {" * 129, 2),
                (STYLE, "p {\n color: " + "var(" * 129, 2),
                (CHAPTER, page("<div>" * 255 + "</div>" * 255), 3),
                (CHAPTER, page('<p ' + ' '.join(f'data-a{i}=""' for i in range(257)) + '/>'), 3),
                (OPF, book()[OPF].replace("One", "x" * (1024 * 1024 + 1)), 3)]:
            with self.subTest(path=path, line=expected_line):
                messages = self.all_findings({**book(), path: sample})
                fatal = [m for m in messages if m["ID"] == "LINT-001"]
                self.assertEqual(len(fatal), 1)
                where = fatal[0]["locations"][0]
                self.assertEqual((where["path"], where["line"]), (path, expected_line))
                self.assertGreater(where["column"], 0)

    def test_css_limit_at_token(self):
        long_url = 'x' * 8193
        rule = f'.a {{ background: url("{long_url}"); }}'
        inline = page('<p id="start"/>', head=f'<style>\n{rule}\n\n</style>')
        for path, value, line, column in [
                (STYLE, '\n' + rule, 2, rule.index("url") + 1),
                (STYLE, f'\n@import "{long_url}";', 2, 9),
                (CHAPTER, inline, 3, rule.index("url") + 1),
                (CHAPTER, page(f'<p\n style="background:url({long_url})"/>'), 3, 7)]:
            with self.subTest(path=path, line=line, column=column):
                issue = self.check({**book(), path: value}, "LINT-001")
                self.assertEqual(issue["locations"], [{"path": path, "line": line, "column": column}])

    def test_style_attribute_points_to_opener(self):
        chapter = page('<p\n id="start" style="padding:1px; background:url(no.png)"/>')
        issue = self.check({**book(), CHAPTER: chapter}, "RSC-007")
        self.assertEqual(issue["locations"], [{"path": CHAPTER, "line": 3, "column": 7}])

    def test_multiline_limit_points_to_opener(self):
        attrs = ' '.join(f'data-a{i}=""' for i in range(257))
        chapter = page('<p\n' + attrs + '\n/>')
        issue = self.check({**book(), CHAPTER: chapter}, "LINT-001")
        self.assertEqual(issue["locations"], [{"path": CHAPTER, "line": 3, "column": 7}])

    def test_url_limit_before_length_storage(self):
        for size in (8193, 65536 + 13, 131072 + 7):
            with self.subTest(size=size):
                href = 'x' * size
                target = changed(book(), CHAPTER, '</body>', f'<a href="{href}">More</a></body>')
                issues = self.all_findings(target)
                self.assertEqual([i["ID"] for i in issues], ["LINT-001"])
                where = issues[0]["locations"][0]
                self.assertEqual((where["path"], where["line"]), (CHAPTER, 3))
        # A data URL only needs its media type, regardless of the payload.
        inline = '<img src="data:image/png;base64,' + 'A' * 131072 + '" alt=""/>'
        self.check(changed(book(), CHAPTER, '</body>', inline + '</body>'))

    def test_local_hyperlink_and_stylesheet_types(self):
        # A hyperlink type is advisory. A stylesheet link keeps its hint and
        # is checked against the declared resource type.
        link = '<a href="#start" type="text/html">Home</a>'
        data = changed(book(), CHAPTER, '</body>', link + '</body>')
        self.check(data)
        self.check(changed(data, CHAPTER, 'type="text/css"', 'type="application/xhtml+xml"'),
                   "OPF-013", warning=True)

    def test_max_depth_and_attributes(self):
        # html + body + 254 divs is exactly the XML depth limit.
        target = '<p id="start" ' + ' '.join(f'data-a{i}=""' for i in range(255)) + '/>'
        self.check({**book(), CHAPTER: page(target + "<div>" * 254 + "</div>" * 254)})

    def test_preserve_findings_at_stop(self):
        for count in (2, 1002):
            body = '<p colspan="2"/>' * count + "\n" + "<div>" * 255 + "</div>" * 255
            self.path.write_bytes(pack({**book(), CHAPTER: page(body)}))
            for args in ((), ("--accessibility",)):
                raw = self.run_cli(self.path, "--dependencies", *args, "--json", "-", status=1)
                r = json.loads(raw.stdout)
                self.assertTrue(r["dependencies"]["truncated"])
                self.assertEqual(r["checker"].get("messagesTruncated", False), count > 1000)
                self.assertEqual(r["checker"]["nError"] - r["checker"].get("nAccessibilityError", 0), count)
                self.assertEqual(r["checker"]["nFatal"], 1)
                self.assertLessEqual(len(r["messages"]), 1000)
                fatal = next(m for m in r["messages"] if m["ID"] == "LINT-001")
                self.assertEqual(fatal["locations"][0]["line"], 4)
        # A previous fatal error must not obscure why validation stopped.
        chapter = page('<p colspan="2"/>' * 1100 + '<p>')
        nav = page('<div>' * 255 + "</div>" * 255)
        errors = self.all_findings({**book(), CHAPTER: chapter, NAV: nav})
        self.assertEqual(len(errors), 1000)
        self.assertTrue({"RSC-016", "LINT-001"} <= {m["ID"] for m in errors})

    def test_identifier_table(self):
        for n in (1, 7, 8, 9, 16, 17, 33, 1025, 8193):
            ids = [f"海{i}-" + "x" * (i % 20) for i in range(n)]
            content = '<p id="start"/>' + ''.join(f'<p id="{v}"/>' for v in ids)
            links = ''.join(f'<a href="#{v}">x</a>' for v in reversed(ids))
            self.check({**book(), CHAPTER: page(content + links)})
            dup = f'<p id="{ids[0]}"/>'
            data = {**book(), CHAPTER: page(content + "\n" + dup + "\n" + dup)}
            errors = self.all_findings(data)
            self.assertEqual([i["locations"][0]["line"] for i in errors], [3, 4, 5])

    def test_local_fragment_checks(self):
        for key in ("start", "海", "café"):
            body = f'<p id="{key}"><a href="#{key}">self</a></p>'
            self.check({**book(), CHAPTER: page(body), NAV: book()[NAV].replace("#start", "#" + key)})
        for key in ("a[b]", "a%ZZ", "a^b"):
            body = f'<p id="start"/><p id="{key}"><a href="#{key}">self</a></p>'
            self.check({**book(), CHAPTER: page(body)}, "RSC-020")
        body = '<p id="start"><a href="#st%61rt">Go</a></p>'
        self.check({**book(), CHAPTER: page(body)})
        body = '<p id="start"><a href="#start">Go</a></p>'
        self.check({**book(), CHAPTER: page(body, '<base href="../nav.xhtml"/>')}, "RSC-012")

    def test_forward_and_backward_links_keep_their_roles(self):
        # A self link doesn't make a non-linear chapter reachable. The nav's
        # link to a different file does, even if it targets the same ID.
        content = '<a href="#start">Next</a><p id="start"/><a href="#start">Back</a>'
        data = changed({**book(), CHAPTER: page(content)}, OPF, 'idref="ch"', 'idref="ch" linear="no"')
        data = changed(data, OPF, "</spine>", '<itemref idref="nav"/></spine>')
        self.check(data)
        self.check(changed(data, NAV, 'text/chapter.xhtml#start', 'nav.xhtml'), "OPF-096")
        # Reference lengths are stored in a compact field. Reject oversized
        # URLs before the backward-link shortcut can accept them.
        key = "x" * 8192
        self.check(changed(book(), CHAPTER, "</body>", f'<p id="{key}"/><a href="#{key}"/></body>'),
                   "LINT-001")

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

    def test_refinements(self):
        def metadata(text):
            return changed(book(), OPF, '</metadata>', text + '</metadata>')
        self.check(metadata('<meta property="title-type" refines="#uid">main</meta>'), "RSC-005")
        self.check(metadata('<meta property="title-type">main</meta>'), "RSC-005")
        self.check(metadata('<meta property="identifier-type" refines="#uid">ISBN</meta>'))
        self.check(metadata('<meta property="identifier-type" refines="#uid">ISBN</meta>' * 2), "RSC-005")
        self.check(metadata('<meta property="collection-type" refines="#c">series</meta>'
                            '<meta property="belongs-to-collection" id="c">Books</meta>'))
        self.check(metadata('<meta property="role" refines="#a">aut</meta>'
                            '<dc:creator id="a">A</dc:creator>'
                            '<meta property="role" refines="#a">ill</meta>'))
        subject = '<dc:subject id="s">Books</dc:subject>'
        term = '<meta property="term" refines="#s">x</meta>'
        authority = '<meta property="authority" refines="#s">code</meta>'
        self.check(metadata(subject + term + authority))
        self.check(metadata(subject + term), "RSC-005")
        self.check(metadata(subject + authority), "RSC-005")
        self.check(metadata('<meta property="pageBreakSource">urn:example:print</meta>'))
        self.check(metadata('<meta property="source-language">en</meta>'
                            '<meta property="target-language">it</meta>'))
        self.check(metadata('<dc:creator xml:lang="">A</dc:creator>'))
        self.check(metadata('<meta property="something">text</meta>'), "OPF-027")
        self.check(metadata('<meta property="media:other">text</meta>'), "OPF-027")
        self.check(metadata('<meta property="rendition:flow">auto</meta>' * 2), "RSC-005")
        self.check(metadata('<meta property="rendition:spread" refines="#ch">landscape</meta>'), "RSC-005")
        self.check(metadata('<dc:date>2026-05-01</dc:date>' * 2), "RSC-005")
        self.check(metadata('<dc:creator xml:lang="xy_JP">Test</dc:creator>'), "OPF-092")
        self.check(metadata('<link rel="record" href="https://example.com/book"/>'), "OPF-094")
        self.check(metadata('<link rel="voicing" href="https://example.com/book" '
                            'media-type="text/plain" refines="#uid"/>'), "OPF-095")
        self.check(metadata('<link rel="record" href="data:text/plain,book" media-type="text/plain"/>'), "RSC-029")
        self.check(changed(book(), OPF, 'idref="ch"',
                           'idref="ch" properties="rendition:flow-auto rendition:flow-paginated"'), "RSC-005")

    def test_legacy_metadata(self):
        field = '<dc:creator xmlns:o="http://www.idpf.org/2007/opf" o:role="aut">A</dc:creator>'
        orig = changed(book(False), OPF, '</metadata>', field + '</metadata>')
        self.check(orig)
        self.check(changed(orig, OPF, 'o:role="aut"', 'o:role="unknown"'), "OPF-052")
        self.check(changed(orig, OPF, '<dc:title>One', '<dc:title>'), "OPF-055", warning=True)
        self.check(changed(orig, OPF, '</metadata>', '<dc:date/></metadata>'), "OPF-054")
        self.check(changed(orig, OPF, 'id="ch"', 'id="ch" fallback-style="missing"'), "OPF-041")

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
        # An unsupported declaration stops this XML parser, not the next resource.
        declaration = ('<!DOCTYPE html [<!ENTITY x SYSTEM "file:///forbidden">]>'
                       '<html xmlns="http://www.w3.org/1999/xhtml">&x;</html>')
        self.check({**book(), CHAPTER: declaration}, "HTM-003")
        errors = self.all_findings({**book(), CHAPTER: declaration, STYLE: "p {"})
        self.assertEqual({m["ID"] for m in errors}, {"HTM-003", "CSS-008"})
        blocked = next(m for m in errors if m["ID"] == "HTM-003")
        self.assertEqual(blocked["locations"][0]["line"], 1)
        self.check({**book(), CHAPTER: page("<div>" * 260 + "</div>" * 260)}, "LINT-001")
        self.check({**book(), CHAPTER: page('<p id="start">' + "文" * 200000 + "</p>")})

    def test_stop_only_the_current_xml_file(self):
        for v3, path, root in ((True, CONTROL, "container"), (True, OPF, "package"),
                               (False, "EPUB/toc.ncx", "ncx")):
            d = book(v3)
            d[path] = f'<!DOCTYPE {root} [<!ENTITY x SYSTEM "urn:blocked">]>' + d[path]
            self.assertEqual([m["ID"] for m in self.all_findings(d)], ["HTM-003"], path)

    def test_missing_package_sections(self):
        for version in (False, True):
            for name in ("manifest", "spine"):
                data = book(version)
                opf = data[OPF]
                data[OPF] = opf[:opf.index("<" + name)] + opf.split("</" + name + ">", 1)[1]
                self.assertTrue(any(m["ID"] == "RSC-005" and "metadata, manifest and spine" in m["message"]
                                    for m in self.all_findings(data)))

    def test_xml_text_and_css_encoding(self):
        d = book(False)
        legacy = '<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML 1.1//EN" "http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd">'
        d[CHAPTER] = legacy + page('<p id="start">A&nbsp;B</p>', v3=False)
        self.check(d)
        self.check(changed(d, CHAPTER, '&nbsp;', '&missing;'), "RSC-016")
        self.check({**book(), CHAPTER: book()[CHAPTER].encode("utf-16")}, "HTM_058")
        self.check({**book(), OPF: book()[OPF].encode("utf-16")}, "RSC-027", warning=True)
        self.check({**book(), STYLE: b'\xef\xbb\xbf@charset "iso-8859-1"; p { color: red; }'})
        self.check({**book(), STYLE: b'@charset "iso-8859-1"; p { color: red; }'}, "CSS-004")
        self.check({**book(), STYLE: b'/* \xff */'}, "CSS-004")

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

    def all_findings(self, data):
        self.path.write_bytes(pack(data))
        return json.loads(self.run_cli("--json", "-", self.path, status=1).stdout)["messages"]

    def test_stylesheet_bytes(self):
        # The first malformed code unit in a comment still has a location.
        for epub3 in (False, True):
            for prefix in ("", "\ufeff"):
                bad = (prefix + "p {}\r\n/* 文🌊").encode() + b"\x8e */"
                loc = self.check({**book(epub3), STYLE: bad}, "CSS-004")["locations"][0]
                self.assertEqual((loc["line"], loc["column"]), (2, 6))
            for endian, order in (("utf-16-le", "little"), ("utf-16-be", "big")):
                valid = ("\ufeff/* 🌊 */\np {}").encode(endian)
                self.check({**book(epub3), STYLE: valid}, "CSS-003", warning=True)
                for bad in (b"\x01", (0xd800).to_bytes(2, order), (0xdfff).to_bytes(2, order),
                            (0xd800).to_bytes(2, order) + (65).to_bytes(2, order)):
                    issue = self.check({**book(epub3), STYLE: valid + bad}, "CSS-004")
                    loc = issue["locations"][0]
                    self.assertEqual((loc["line"], loc["column"]), (2, 5))
        for label in ("utf8", "UTF-8", "unicode-1-1-utf-8"):
            self.check({**book(), STYLE: f'@charset "{label}"; p {{ color: red }}'})

    def test_spread_and_refinements(self):
        for key, value in (("spread", "portrait"), ("orientation", "portrait")):
            d = changed(book(), OPF, "</metadata>", f'<meta property="rendition:{key}">{value}</meta></metadata>')
            self.check(d, "OPF-086" if key == "spread" else None, warning=True)
        d = changed(book(), OPF, 'idref="ch"', 'idref="ch" properties="rendition:spread-portrait"')
        self.check(d, "OPF-086", warning=True)
        d = changed(book(), OPF, "</metadata>", '<meta property="title-type" refines="title">main</meta></metadata>')
        self.assertEqual([i["ID"] for i in self.all_findings(d)], ["RSC-005"])

    def test_empty_refinements(self):
        for value in ("", "wrong", "#"):
            meta = f'<meta property="title-type" refines="{value}">main</meta>'
            data = changed(book(), OPF, "</metadata>", meta + "</metadata>")
            self.assertEqual([m["ID"] for m in self.all_findings(data)], ["RSC-005"])
        modified = changed(book(), OPF, 'property="dcterms:modified"', 'property="dcterms:modified" refines=""')
        findings = self.all_findings(modified)
        self.assertTrue(any("unrefined" in m["message"] for m in findings))
        extra = '<meta property="media:duration" refines="#uid">1s</meta>'
        self.check(changed(book(), OPF, "</metadata>", extra + "</metadata>"), "RSC-005")

    def test_overlay_durations(self):
        data = changed(book(), OPF, 'id="ch"', 'id="ch" media-overlay="mo"')
        data = changed(data, OPF, "</manifest>",
                       '<item id="mo" href="a.smil" media-type="application/smil+xml"/></manifest>')
        data["EPUB/a.smil"] = ('<smil xmlns="http://www.w3.org/ns/SMIL" version="3.0"><body>'
                              '<par><text src="text/chapter.xhtml#start"/></par></body></smil>')
        one = '<meta property="media:duration" refines="#mo">00:01:00.2</meta>'
        total = '<meta property="media:duration">60.2s</meta>'

        def overlay(metadata):
            return changed(data, OPF, "</metadata>", metadata + "</metadata>")

        for seconds in ("59.2", "60.2", "61.2"):
            self.check(overlay(one + total.replace("60.2", seconds)))
        for seconds in ("59.199", "61.201"):
            self.check(overlay(one + total.replace("60.2", seconds)), "MED_016", warning=True)
        for bad in (one * 2 + total, one + total * 2, one + total + one.replace("#mo", "#ch")):
            self.check(overlay(bad), "RSC-005")

        empty = total.replace("<meta ", '<meta refines="" ')
        self.assertTrue(any("individual and total" in m["message"] for m in self.all_findings(overlay(one + empty))))
        self.assertEqual([m["ID"] for m in self.all_findings(overlay(one + total + empty))], ["RSC-005"])
        wrong_total = total.replace("60.2", "30")
        for target in ("#uid", "#ch", "#absent"):
            extra = one.replace("#mo", target)
            findings = self.all_findings(overlay(one + wrong_total + "\n" + extra))
            self.assertCountEqual([m["ID"] for m in findings], ["RSC-005", "MED_016"])
            err = next(m for m in findings if m["ID"] == "RSC-005")
            self.assertEqual(err["locations"][0]["line"], 6)
        blocked = overlay(one + total)
        blocked["EPUB/a.smil"] = ('<!DOCTYPE smil [<!ENTITY x SYSTEM "urn:blocked">]>'
                                  + blocked["EPUB/a.smil"])
        self.assertEqual([m["ID"] for m in self.all_findings(blocked)], ["HTM-003"])
        not_targeted = changed(overlay(one + total), "EPUB/a.smil", "text/chapter.xhtml#start", "nav.xhtml")
        self.check(not_targeted, "MED_013")

        data = changed(data, OPF, "</manifest>",
                       '<item id="mo2" href="b.smil" media-type="application/smil+xml"/>'
                       '<item id="ch2" href="text/next.xhtml" media-type="application/xhtml+xml" '
                       'media-overlay="mo2"/></manifest>')
        data = changed(data, OPF, "</spine>", '<itemref idref="ch2"/></spine>')
        data["EPUB/text/next.xhtml"] = data[CHAPTER]
        data["EPUB/b.smil"] = data["EPUB/a.smil"].replace("chapter.xhtml", "next.xhtml")
        both = one + '<meta property="media:duration" refines="#mo2">0.5min</meta>'
        self.check(overlay(both + total.replace("60.2s", "90200ms")))
        self.check(overlay(both + total), "MED_016", warning=True)
        partial = self.all_findings(overlay(one + total.replace("60.2s", "90s")))
        self.assertEqual({m["ID"] for m in partial}, {"RSC-005"})

    def test_external_svg_embeds(self):
        original = changed(book(), OPF, "</manifest>",
                           '<item id="art" href="art.svg" media-type="image/svg+xml"/></manifest>')
        original["EPUB/art.svg"] = '<svg xmlns="http://www.w3.org/2000/svg"><g/></svg>'
        for element in ('<img src="../art.svg" alt=""/>', '<object data="../art.svg"/>',
                        '<iframe src="../art.svg"></iframe>', '<span style="background:url(../art.svg)"/>',
                        '<video poster="../art.svg"/>'):
            data = changed(original, CHAPTER, "</p>", element + "</p>")
            self.check(data)
            self.check(changed(data, OPF, 'id="ch"', 'id="ch" properties="svg"'))
        self.check(changed(original, OPF, 'id="ch"', 'id="ch" properties="svg"'), "OPF-015")

    def test_both_ends_of_a_duplicate(self):
        for v3 in (False, True):
            data = changed(book(v3), CHAPTER, "</body>", '\n<p id="start">Two</p>\n<p id="start">Three</p></body>')
            errors = [i for i in self.all_findings(data) if i["ID"] == "RSC-005"]
            self.assertEqual([i["locations"][0]["line"] for i in errors], [3, 4, 5])
            self.assertTrue(all("start" in i["message"] for i in errors))

            data = changed(book(v3), OPF, "</metadata>",
                           '<dc:subject id="uid">A</dc:subject>\n<dc:subject id="uid">B</dc:subject></metadata>')
            errors = [i for i in self.all_findings(data) if i["ID"] == "RSC-005"]
            self.assertEqual([i["locations"][0]["line"] for i in errors], [3, 5, 6])
            self.assertTrue(all("uid" in i["message"] for i in errors))

    def test_order_is_per_element(self):
        links = ''.join(f'<li><a href="text/chapter.xhtml#{key}">{key}</a></li>'
                        for key in ("also", "start", "end"))
        data = changed(book(), OPF, 'id="ch"', 'id="ch" properties="svg"')
        data[NAV] = page(f'<nav epub:type="toc"><ol>{links}</ol></nav>')
        for attrs in ('id="start" xml:id="also"', 'xml:id="also" id="start"'):
            data[CHAPTER] = page(f'<svg xmlns="http://www.w3.org/2000/svg" {attrs}/>'
                                 + '<p/>' * 100 + '<p id="end">End</p>')
            self.check(data)
            self.check(changed(data, NAV, "#also", "#end"), "NAV-011", warning=True)

    def test_optional_control_file(self):
        for name in ("signatures", "encryption"):
            invalid = {**book(), f"META-INF/{name}.xml": book()[CONTROL]}
            self.assertEqual([m["ID"] for m in self.all_findings(invalid)], ["RSC-005"])

    def test_ignore_unrelated_container_tree(self):
        data = book()
        data[CONTROL] = data[CONTROL].replace("<container ", "<other ").replace("</container>", "</other>")
        data[OPF] = "not a package"
        self.assertEqual([m["ID"] for m in self.all_findings(data)], ["RSC-005"])

    def test_shared_metadata_must_be_readable(self):
        other = "EPUB/other.opf"
        root = f'<rootfile full-path="{other}" media-type="application/oebps-package+xml"/>'
        data = changed(book(), CONTROL, "</rootfiles>", root + "</rootfiles>")
        data = changed(data, OPF, "</metadata>", "<dc:type>edupub</dc:type>"
                       '<meta property="schema:accessibilityFeature">readingOrder</meta></metadata>')
        data[other] = data[OPF]
        for shared in ('<!DOCTYPE metadata [<!ENTITY x SYSTEM "urn:blocked">]><metadata/>', '<other/>'):
            data["META-INF/metadata.xml"] = shared
            found = self.all_findings(data)
            self.assertFalse(any("missing the EDUPUB type" in m["message"] for m in found))
            self.assertEqual(sum(m["locations"][0]["path"] == "META-INF/metadata.xml" for m in found), 1)

    def test_dictionary_scope(self):
        def dictionary(entries):
            data = changed(book(), OPF, "</metadata>", "<dc:type>dictionary</dc:type></metadata>")
            return changed(data, CHAPTER, "</body>",
                           '<section epub:type="dictionary">' + entries + '</section>'
                           '<article><p>Ordinary article outside the dictionary.</p></article></body>')

        term = "<p><dfn>Sea</dfn> A body of water.</p>"
        short = f'<aside hidden="" epub:type="condensed-entry">{term}</aside>'
        self.check(dictionary("<article>" + term + "</article>"))
        self.check(dictionary("<article>" + term + short + "</article>"))
        for entry in (term, "<article>" + short + "</article>", "<article/>",
                      "<article>" + term + "<div>" + short + "</div></article>",
                      "<article>" + term + short.replace('hidden=""', "") + "</article>"):
            self.check(dictionary(entry), "RSC-005")

        for position in ("<section", "</body>"):
            data = dictionary("<article>" + term + "</article>")
            misplaced = '<aside epub:type="condensed-entry"><p>Note</p></aside>'
            data = changed(data, CHAPTER, position, misplaced + position)
            errors = self.all_findings(data)
            self.assertEqual([m["ID"] for m in errors], ["RSC-005", "RSC-005"])

    def test_region_navigation(self):
        data = changed(book(), OPF, "</manifest>", '<item id="regions" href="regions.xhtml" '
                       'media-type="application/xhtml+xml" properties="data-nav"/></manifest>')
        data = changed(data, OPF, 'idref="ch"', 'idref="ch" properties="rendition:layout-pre-paginated"')
        data = changed(data, CHAPTER, '</head>', '<meta name="viewport" content="width=600,height=900"/></head>')
        link = '<a href="text/chapter.xhtml#xywh=percent:5,5,15,15"></a>'
        follow = '<ol><li>' + link + '</li></ol>'

        def regions(content):
            nav = '<nav epub:type="region-based"><ol><li>' + content + '</li></ol></nav>'
            return {**data, 'EPUB/regions.xhtml': page(nav)}

        for attr in ("", ' epub:type=""', ' epub:type="  "'):
            d = changed(regions(link), "EPUB/regions.xhtml", ' epub:type="region-based"', attr)
            errors = self.all_findings(d)
            self.assertEqual([m["ID"] for m in errors], ["RSC-005"])
            self.assertEqual(errors[0]["locations"][0]["line"], 3)
        for valid in (link, link + follow, '<span>' + link * 2 + '</span>'):
            self.check(regions(valid))
        for invalid in ("", follow, link * 2, link + follow * 2, '<span>' + link + '</span>',
                        '<span><b/>' + link + '</span>', '<a/>', "text" + link, link + "text",
                        '<span>x' + link * 2 + '</span>'):
            self.check(regions(invalid), "RSC-005")
        for child in ("<template/>", '<svg xmlns="http://www.w3.org/2000/svg"/>'):
            pair = regions("<span>" + child * 2 + "</span>")
            empty = changed(regions(link), 'EPUB/regions.xhtml', '<li>' + link + '</li>', child)
            for d in (pair, empty):
                if child.startswith("<svg"):
                    d = changed(d, OPF, 'properties="data-nav"', 'properties="data-nav svg"')
                self.check(d, "RSC-005")
        self.check(regions(link.replace('</a>', '<b>Text</b></a>')), "RSC-017", warning=True)

    def test_fixed_layout_diagnostics(self):
        props = ["rendition:layout-pre-paginated", "rendition:layout-reflowable"]
        global_fixed = changed(book(), OPF, "</metadata>",
                               '<meta property="rendition:layout">pre-paginated</meta></metadata>')
        self.check(changed(global_fixed, OPF, 'idref="ch"', 'idref="ch" properties="' + props[1] + '"'))
        for pair in (props, props[::-1]):
            data = changed(book(), OPF, 'idref="ch"', f'idref="ch" properties="{" ".join(pair)}"')
            self.assertEqual({m["ID"] for m in self.all_findings(data)}, {"RSC-005", "HTM-046"})
        data = changed(book(), OPF, 'idref="ch"', 'idref="ch" properties="' + props[0] + '"')
        data = changed(data, CHAPTER, '</head>', '<meta name="viewport" content="initial-scale=1"/>'
                       '<meta name="viewport" content="width=600,height=900"/></head>')
        findings = self.all_findings(data)
        self.assertEqual([m["ID"] for m in findings], ["HTM_056"] * 2)
        self.assertIn("width", findings[0]["message"])
        self.assertIn("height", findings[1]["message"])

    def test_side_by_side(self):
        for epub3, name, data, expected in version_examples():
            with self.subTest(epub3=epub3, name=name):
                self.check(data, expected)

    def test_version_specific_constraints(self):
        v2, v3 = book(False), book()
        self.check(changed(v2, OPF, "</metadata>", "<dc:subject/></metadata>"))
        self.check(changed(v3, OPF, "</metadata>", "<dc:subject/></metadata>"), "RSC-005")
        self.check(changed(v2, CHAPTER, '<html ', '<html lang="en" '))
        self.check(changed(v3, CHAPTER, '<html ', '<html lang="fr" '), "RSC-005")
        self.check({**v2, STYLE: "p {direction: rtl}"})
        self.check(changed(v3, NAV, "<nav ", '<nav aria-label="x" '), "RSC-005")
        self.check(changed(v3, CHAPTER, "<body>", '<body role="doc-cover">'), "RSC-005")
        self.check(changed(v3, CHAPTER, "<body>", '<body epub:type="index">'))

    def test_fixed_layout(self):
        d = changed(book(), OPF, "</metadata>",
                    '<meta property="rendition:layout">pre-paginated</meta></metadata>')
        self.check(d, "HTM-046")
        for v, code in (("width=600,height=900", None), ("width=600", "HTM_056"),
                        ("width=20px,height=100", "HTM_057"), ("width=1,width=2,height=1", "HTM_059")):
            self.check(changed(d, CHAPTER, "</head>", f'<meta name="viewport" content="{v}"/></head>'), code)
        self.check(changed(d, OPF, 'idref="ch"', 'idref="ch" properties="rendition:layout-reflowable"'))

    def test_svg_and_unicode(self):
        d = changed(book(), OPF, "</manifest>",
                    '<item id="art" href="art.svg" media-type="image/svg+xml"/></manifest>')
        d["EPUB/art.svg"] = '<svg xmlns="http://www.w3.org/2000/svg"><g id="shape"/></svg>'
        d = changed(d, CHAPTER, "</p>", '<img src="../art.svg#shape" alt="art"/></p>')
        self.check(d)
        self.check(changed(d, OPF, 'id="ch"', 'id="ch" properties="svg"'))
        self.check(changed(d, CHAPTER, "#shape", "#bad"), "RSC-012")
        self.check(changed(d, "EPUB/art.svg", "<svg", '<?xml-stylesheet href="ghost.css"?><svg'), "RSC-007")
        self.check(changed(d, CHAPTER, "</p>", '<svg xmlns="http://www.w3.org/2000/svg"/></p>'), "OPF-014")
        d["EPUB/ärte.svg"] = d.pop("EPUB/art.svg")
        d = changed(d, CHAPTER, "art.svg", "a%CC%88rte.svg")
        self.check(changed(d, OPF, "art.svg", "%C3%A4rte.svg"))

    def test_multirendition_and_collections(self):
        d = changed(book(), CONTROL, "</rootfiles>",
                    '<rootfile full-path="EPUB/second.opf" media-type="application/oebps-package+xml"/></rootfiles>')
        d["EPUB/second.opf"] = d[OPF]
        self.check(d, "RSC-019", warning=True)
        d["META-INF/metadata.xml"] = '<metadata xmlns="http://www.idpf.org/2013/metadata"/>'
        self.check(d, "RSC-005")
        p = changed(book(), OPF, "</package>", '<collection role="preview"><link href="style.css"/></collection></package>')
        self.check(p, "OPF-075")
        self.check(changed(book(), OPF, "</metadata>", "<dc:type>dictionary</dc:type></metadata>"), "OPF-078")

    def test_error_limit_keeps_counts(self):
        d = book()
        d[CHAPTER] = page('<p id="start"/>' * 1100)
        self.path.write_bytes(pack(d))
        out = json.loads(self.run_cli("--json", "-", self.path, status=1).stdout)
        self.assertEqual(len(out["messages"]), 1000)
        self.assertTrue(out["checker"]["messagesTruncated"])
        # Include the first use of the duplicated ID as well as the repeats.
        self.assertEqual(out["checker"]["nError"], 1100)

    def test_navigation_and_url_context(self):
        base = changed(book(), CHAPTER, "</head>", '<base href="https://example.org/docs/"/></head>')
        self.check(changed(base, CHAPTER, "</p>", '<a href="/pages?a=b">web</a></p>'))
        self.check(changed(book(), CHAPTER, "</head>", '<link rel="license" href="https://example.org"/></head>'))
        self.check(changed(book(), CHAPTER, "../style.css", "https://example.org/main.css"), "RSC-006")
        self.check(changed(book(), NAV, "text/chapter.xhtml#start", "book.opf#epubcfi(/6/2[id]!)"), "RSC-020")
        self.check(changed(book(), NAV, "text/chapter.xhtml#start", "book.opf#epubcfi(/6/2%5Bid%5D!)"))
        self.check(changed(book(), CHAPTER, "</p>", '<a href="#xyn=percent:2,3">area</a></p>'))
        self.check(changed(book(), NAV, '<a href="text/chapter.xhtml#start">', '<a>'))
        d = changed(book(), OPF, "</spine>", '<itemref idref="nav" linear="no"/></spine>')
        self.check(d, "OPF-096")
        self.check(changed(d, NAV, "</ol>", '<li><a href="nav.xhtml">Contents</a></li></ol>'))

    def test_table_cell_attributes(self):
        for v3 in (False, True):
            d = book(v3)
            for attr in ('colspan="3"', 'rowspan="2"', 'headers="h"', 'scope="col"', 'abbr="A"'):
                with self.subTest(epub3=v3, attr=attr):
                    issue = self.check(changed(d, CHAPTER, '<p ', f'<p {attr} '), "RSC-005")
                    self.assertEqual(issue["locations"][0]["path"], CHAPTER)
            cells = ('<table><tr><th id="h" scope="colgroup" colspan="3">Header</th></tr>'
                     '<tr><td colspan="3" headers="h">Value</td></tr></table>')
            self.check(changed(d, CHAPTER, '</body>', cells + '</body>'))
        for bad in ('colspan="0"', 'colspan="1001"', 'colspan="-2"', 'rowspan="65535"', 'rowspan="two"'):
            table = f'<table><tr><td {bad}>Text</td></tr></table>'
            self.check(changed(book(), CHAPTER, '</body>', table + '</body>'), "RSC-005")
        self.check(changed(book(), CHAPTER, '</body>', '<table><tr><td rowspan="0">All</td></tr></table></body>'))

    def test_table_header_references(self):
        data = book()
        cells = ('<td headers="left right">Value</td>'
                 '<th id="left" scope="row">Left</th><th id="right">Right</th>')
        table = '<table><tr>' + cells + '</tr></table>'
        self.check(changed(data, CHAPTER, '</body>', table + '</body>'))
        for refs in ('missing', 'start', 'left left'):
            invalid = table.replace('left right', refs)
            self.check(changed(data, CHAPTER, '</body>', invalid + '</body>'), "RSC-005")
        for second in ('<table><tr><td headers="left">Other</td></tr></table>',
                       '<table><tr><th id="self" headers="self">Self</th></tr></table>'):
            self.check(changed(data, CHAPTER, '</body>', table + second + '</body>'), "RSC-005")
        nested = '<table><tr><td headers="left">' + table + '</td></tr></table>'
        self.check(changed(data, CHAPTER, '</body>', nested + '</body>'), "RSC-005")

    def test_attribute_placement(self):
        # Spellings valid on other elements must not leak into general-purpose markup.
        for version in (False, True):
            for key in ("autoplay", "controls", "action", "poster", "border", "value", "width",
                        "height", "checked", "datetime", "cols", "rows", "required", "start",
                        "accept", "formaction", "rules", "span", "download", "usemap", "for"):
                with self.subTest(epub3=version, key=key):
                    issue = self.check(changed(book(version), CHAPTER, "<p ", f'<p {key}="1" '), "RSC-005")
                    self.assertIn('"' + key + '"', issue["message"])
        for invalid in ('<table><tr><td scope="col">A</td></tr></table>',
                        '<table><tr><td abbr="a">A</td></tr></table>',
                        '<em name="x">X</em>', '<strong type="test">X</strong>',
                        '<div rows="1"/>', '<div cols="1"/>', '<ol checked="checked"><li>A</li></ol>',
                        '<ul start="1"><li>A</li></ul>', '<blockquote href="#start">A</blockquote>',
                        '<p><input href="#start"/></p>'):
            self.check(changed(book(), CHAPTER, '</body>', invalid + '</body>'), "RSC-005")

        valid = ('<ol reversed="reversed" start="3" type="i"><li value="2">Two</li></ol>'
                 '<p><label for="a">A</label><input id="a" type="text" required="required"/>'
                 '<textarea rows="1" cols="10">Text</textarea><meter min="0" max="2" value="1"/>'
                 '<a download="example" href="#start">Link</a><data value="1">One</data></p>'
                 '<table><colgroup span="2"/><tr><th scope="row" abbr="a">A</th><td>B</td></tr></table>')
        self.check(changed(book(), CHAPTER, '</body>', valid + '</body>'))
        for a in ('onmadeup="x"', 'onbeforeunload="x"', 'xml:id="other"'):
            self.check(changed(book(), CHAPTER, '<p ', f'<p {a} '), "RSC-005")
        script = changed(book(), OPF, 'id="ch"', 'id="ch" properties="scripted"')
        self.check(changed(script, CHAPTER, '<p ', '<p onclick="run()" '))
        self.check(changed(script, CHAPTER, '<body>', '<body onbeforeunload="run()">'))
        self.check(changed(book(False), CHAPTER, '</p>', '<a href="#start" target="_blank">A</a></p>'))
        self.check(changed(book(False), CHAPTER, '</p>', '<a name="x">A</a></p>'), "RSC-005")
        legacy = '<table summary="Test"><tr><td abbr="a" scope="col">A</td></tr></table>'
        self.check(changed(book(False), CHAPTER, '</body>', legacy + '</body>'))
        self.check(changed(book(), CHAPTER, '</body>', legacy + '</body>'), "RSC-005")

    def test_attributes_and_accessibility(self):
        for v3 in (False, True):
            for problem in ('foo="z"', 'href="foo"', 'name="test"', 'dir="down"'):
                self.check(changed(book(v3), CHAPTER, '<p ', '<p ' + problem + ' '), "RSC-005")
        for problem in ('role="unknown-role"', 'aria-unrecognized="label"', 'aria-hidden="maybe"',
                        'aria-level="0"', 'aria-labelledby="missing"', 'aria-describedby="start missing"'):
            self.check(changed(book(), CHAPTER, '<p ', '<p ' + problem + ' '), "RSC-005")
        self.check({**book(), CHAPTER: page('<p id="start" aria-describedby="b c">A</p>'
                                            '<p id="b">B</p><p id="c">C</p>')})
        self.check(changed(book(), CHAPTER, '<p ', '<p data-meaning="text" dir="auto" role="paragraph" '))
        for invalid in ('<p><a href="#start"><div/></a></p>', '<p><span><div/></span></p>',
                        '<details/>', '<details><p/><summary/></details>', '<li/>', '<dt/>',
                        '<figure><p/><figcaption/><p/></figure>', '<style>p{color:red}</style>'):
            self.check(changed(book(), CHAPTER, '</body>', invalid + '</body>'), "RSC-005")
        for valid in ('<details><summary>More</summary><p/></details>',
                      '<a href="#start"><div/></a>', '<figure><p/><figcaption>Fig</figcaption></figure>'):
            self.check(changed(book(), CHAPTER, '</body>', valid + '</body>'))

    def test_semantic_markup(self):
        self.check(changed(book(), CHAPTER, 'rel="stylesheet"', 'rel="StyleSheet"'))
        mixed = changed(book(), CHAPTER, 'rel="stylesheet"', 'rel="StyleSheet"')
        self.check(changed(mixed, CHAPTER, "../style.css", "gone.css"), "RSC-007")
        self.check(changed(book(), CHAPTER, '<p ', '<p epub:type="madeup:value" '), "OPF-028")
        typed = changed(book(), CHAPTER, '<p ', '<p epub:type="custom:value" ')
        self.check(changed(typed, CHAPTER, '<html ', '<html epub:prefix="custom: https://example.org/" '))
        self.check(changed(book(), CHAPTER, '<head>', '<head epub:prefix="custom: https://example.org/">'), "RSC-005")
        self.check(changed(book(), CHAPTER, '<p ', '<p its-term="yes" '))
        self.check(changed(book(), CHAPTER, '<p ', '<p xmlns:c="https://example.w3.org" c:flag="1" '), "HTM_054")
        self.check(changed(book(), CHAPTER, '<p ', '<p xmlns:c="https://example.org/w3.org" c:flag="1" '))
        self.check(changed(book(), CHAPTER, '</p>', '<my-note custom-flag="1">Text</my-note></p>'))
        self.check(changed(book(), CHAPTER, '</p>', '<time>2024-02-29</time></p>'))
        for value in ('2019-01-25 12:12:12-0500', '12:35', 'P2DT12H03M20S', '2019-W01', '02-28'):
            self.check(changed(book(), CHAPTER, '</p>', f'<time datetime="{value}">Text</time></p>'))
        for value in ('not a time', '12:68', '2023-02-29', '2026-12-12A10:42', 'PT2S3M'):
            self.check(changed(book(), CHAPTER, '</p>', f'<time datetime="{value}">Text</time></p>'), "RSC-005")

    def test_svg_foreign_content(self):
        d = changed(book(), OPF, 'id="ch"', 'id="ch" properties="svg"')
        body = '<body xmlns="http://www.w3.org/1999/xhtml"><p>Text</p></body>'
        svg = '<svg xmlns="http://www.w3.org/2000/svg"><foreignObject>' + body + '</foreignObject></svg>'
        self.check(changed(d, CHAPTER, '</body>', svg + '</body>'))
        broken = svg.replace(body, body + body)
        self.check(changed(d, CHAPTER, '</body>', broken + '</body>'), "RSC-005")

    def test_collection_fragments(self):
        markup = ('<collection role="preview"><collection role="manifest">'
                  '<link href="text/chapter.xhtml"/></collection>'
                  '<link href="text/chapter.xhtml#start"/></collection>')
        preview = changed(book(), OPF, '</package>', markup + '</package>')
        self.check(preview)
        for broken in ('<!DOCTYPE html [<!ENTITY x SYSTEM "urn:blocked">]><html/>', '<other/>'):
            errors = self.all_findings({**preview, CHAPTER: broken})
            self.assertNotIn("RSC-012", {m["ID"] for m in errors})
        self.check(changed(preview, OPF, '#start', '#missing'), "RSC-012")

    def test_error_samples_over_multiple_documents(self):
        d = book()
        d[CHAPTER] = page('<p id="start"/>' * 1005)
        d[NAV] = d[NAV].replace("</body>", '<p id="dup"/>' * 1020 + "</body>")
        self.path.write_bytes(pack(d))
        result = json.loads(self.run_cli("--json", "-", self.path, status=1).stdout)
        self.assertEqual(result["checker"]["nError"], 1005 + 1020)
        self.assertEqual(len(result["messages"]), 1000)
        self.assertTrue(result["checker"]["messagesTruncated"])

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
