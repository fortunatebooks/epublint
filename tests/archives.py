"""Generate small structural ZIP cases without shipping binary fixtures."""
import io
import json
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile

from books import CHAPTER, CONTROL, OPF, STYLE, book, changed, pack, page

CLI = Path(sys.argv.pop(1)).resolve()


def replace_int(data, offset, fmt, value):
    out = bytearray(data)
    struct.pack_into("<" + fmt, out, offset, value)
    return bytes(out)


def zip64_directory(data):
    """Represent only the central directory offsets with ZIP64 sentinels."""
    eocd = data.rindex(b"PK\x05\x06")
    count, length, offset = struct.unpack_from("<HII", data, eocd + 10)
    end64 = struct.pack("<IQHHIIQQQQ", 0x06064B50, 44, 45, 45, 0, 0, count, count, length, offset)
    locator = struct.pack("<IIQI", 0x07064B50, 0, eocd, 1)
    return data[:eocd] + end64 + locator + data[eocd:eocd + 8] + b"\xff" * 12 + data[eocd + 20:]


def change_last_stream(raw, before=0, after=b"", truncate=0):
    """Pad or shorten the final Deflate stream without breaking ZIP offsets."""
    directory = raw.rindex(b"PK\x01\x02")
    local = struct.unpack_from("<I", raw, directory + 42)[0]
    old = struct.unpack_from("<I", raw, directory + 20)[0]
    padding = b"\0\0\0\xff\xff" * ((before + 4) // 5)
    extra = len(padding) + len(after) - truncate
    raw = replace_int(replace_int(raw, directory + 20, "I", old + extra), local + 18, "I", old + extra)
    end = raw.rindex(b"PK\x05\x06")
    offset = struct.unpack_from("<I", raw, end + 16)[0]
    raw = replace_int(raw, end + 16, "I", offset + extra)
    start = local + 30 + sum(struct.unpack_from("<HH", raw, local + 26))
    return raw[:start] + padding + raw[start:offset - truncate] + after + raw[offset:]


class NonSeekable(io.BytesIO):
    def seek(self, *args):
        raise io.UnsupportedOperation()


def descriptors(force_zip64):
    out = NonSeekable()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, value in book().items():
            if name == "mimetype":
                z.writestr(name, value, zipfile.ZIP_STORED)
            else:
                with z.open(name, "w", force_zip64=force_zip64) as f:
                    f.write(value if isinstance(value, bytes) else value.encode())
    return out.getvalue()


class ArchiveTest(unittest.TestCase):
    def reports(self, inputs):
        with tempfile.TemporaryDirectory() as temp:
            for i in range(0, len(inputs), 24):
                files = []
                for j, data in enumerate(inputs[i:i + 24]):
                    f = Path(temp) / f"{j}.epub"
                    f.write_bytes(data)
                    files.append(f)
                cmd = [CLI, "--json", "-", *files]
                p = subprocess.run(cmd, capture_output=True, timeout=20)
                self.assertIn(p.returncode, (0, 1), p.stderr[:512])
                rows = [json.loads(l) for l in p.stdout.splitlines()]
                self.assertEqual(len(rows), len(files))
                rejected = any(r["checker"]["nError"] or r["checker"]["nFatal"] for r in rows)
                self.assertEqual(p.returncode, int(rejected))
                yield from rows

    def test_descriptors_and_zip64(self):
        data = pack(book())
        comment = b"Short comment with PK\x05\x06 inside it."
        valid = [data, zip64_directory(data), descriptors(False), descriptors(True),
                 data[:-2] + struct.pack("<H", len(comment)) + comment]
        for row in self.reports(valid):
            self.assertEqual(row["messages"], [])

    def test_early_stop(self):
        good = pack(book())
        bad_container = book()
        bad_container["META-INF/container.xml"] += "<"
        bad_container[OPF] = "not a package"
        missing = book()
        del missing[OPF]
        inputs = [b"", b"PK", b"q" * 65557, zip64_directory(good)[:-25], pack(bad_container),
                  pack(missing), pack({**book(), OPF: ""}), good]
        expected = ["PKG-008", "PKG-008", "PKG-008", "PKG-008", "RSC-016", "OPF-002", "RSC-016", None]
        for r, code in zip(self.reports(inputs), expected):
            if code:
                self.assertIn(code, [m["ID"] for m in r["messages"]])
                if code == "RSC-016":
                    self.assertEqual(r["checker"]["nFatal"], 1)
            else:
                self.assertFalse(r["messages"])

    def test_directory_limits(self):
        original = pack(book())
        end = original.rindex(b"PK\x05\x06")
        large = zip64_directory(original)
        end64 = large.rindex(b"PK\x06\x06")
        bad_count = replace_int(replace_int(large, end64 + 24, "Q", 65536), end64 + 32, "Q", 65536)
        # Only the classic count is saturated, offsets and sizes are real.
        count_only = bad_count[:-10] + original[-10:]
        bad_length = replace_int(original, end + 12, "I", 16 * 1024**2 + 1)
        central = original.index(b"PK\x01\x02")
        too_big = replace_int(original, central + 24, "I", 256 * 1024**2 + 1)
        for r in self.reports([bad_count, count_only, bad_length, too_big]):
            self.assertEqual([m["ID"] for m in r["messages"]], ["LINT-001"])
        # ZIP64 records are also allowed without classic sentinel fields.
        optional = large[:-14] + original[-14:]
        self.assertEqual(next(self.reports([optional]))["messages"], [])
        mismatch = replace_int(replace_int(optional, end64 + 24, "Q", 65536), end64 + 32, "Q", 65536)
        self.assertEqual(next(self.reports([mismatch]))["messages"][0]["ID"], "PKG-004")
        wrong = replace_int(large, large.rindex(b"PK\x05\x06") + 12, "I", 17)
        self.assertEqual(next(self.reports([wrong]))["messages"][0]["ID"], "PKG-004")

        wrong_offset = replace_int(optional, end64 + 48, "Q", 0)
        self.assertEqual(next(self.reports([wrong_offset]))["messages"][0]["ID"], "PKG-004")

    def test_streamed_empty_document(self):
        # The entry expands to zero bytes. Enough empty stored Deflate blocks
        # put its packed size over the contiguous buffer limit. Expat still
        # needs the final empty block to detect the missing root element.
        data = book()
        del data[OPF]
        data[OPF] = ""
        raw = pack(data)
        streamed = change_last_stream(raw, 3 * 1024 * 1024)
        with zipfile.ZipFile(io.BytesIO(streamed)) as archive:
            self.assertEqual(archive.read(OPF), b"")
        simple, large = self.reports([pack(data), streamed])
        self.assertEqual(simple, large)
        self.assertIn("RSC-016", {m["ID"] for m in large["messages"]})

    def test_largest_classic_directory(self):
        # zipfile uses a classic end record at exactly 65,535 members. No ZIP64
        # locator exists, even though the member count is all ones.
        buf = io.BytesIO()
        data = book()
        with zipfile.ZipFile(buf, "w", allowZip64=False) as archive:
            for name, value in data.items():
                archive.writestr(name, value)
            for i in range(65535 - len(data)):
                archive.writestr(f"META-INF/test-{i}", b"")
        del archive
        report = next(self.reports([buf.getvalue()]))
        self.assertEqual(report["checker"]["nFatal"], 0)
        self.assertNotIn("PKG-004", {m["ID"] for m in report["messages"]})

    def test_corrupt_records(self):
        data = pack(book())
        central = data.index(b"PK\x01\x02")
        second = data.index(b"PK\x01\x02", central + 1)
        eocd = data.rindex(b"PK\x05\x06")
        desc = descriptors(False)
        desc_crc = desc.index(b"PK\x07\x08") + 4
        malformed = [
            replace_int(data, central + 24, "I", 300 * 1024 * 1024),
            replace_int(data, eocd + 16, "I", 0xFFFFFFFE),
            replace_int(data, eocd + 4, "H", 2),
            replace_int(data, eocd + 10, "H", 0xFFFF),
            replace_int(data, central + 28, "H", 0xFFFF),
            replace_int(data, central + 10, "H", 99),
            replace_int(data, central + 8, "H", 1),
            replace_int(data, second + 42, "I", 1),
            replace_int(data, 26, "H", 0),
            replace_int(data, 14, "I", 0xCAFE),
            replace_int(desc, desc_crc, "I", 0xCAFE),
            replace_int(zip64_directory(data), eocd + 64, "Q", 0xFFFFFFFFFFFFFFFF),
        ]
        for row in self.reports(malformed):
            self.assertGreater(row["checker"]["nFatal"] + row["checker"]["nError"], 0)

    def test_alternating_read_sizes(self):
        # Include both sides of the ZIP tail window, zero-byte members and
        # compressible data large enough to exercise both decode paths.
        base = pack(book())
        cases = []
        rng = random.Random(5)
        for size in [65557 - len(base), 65558 - len(base)]:
            cases.append(base[:-2] + struct.pack("<H", size) + b"!" * size)
        stream = io.BytesIO(base)
        with zipfile.ZipFile(stream, "a", zipfile.ZIP_DEFLATED) as z:
            for i, value in enumerate((b"", rng.randbytes(80000), b"small", b"x" * (4 * 1024 * 1024),
                                       b"", rng.randbytes(100), b"y" * (7 * 1024 * 1024), b"end")):
                z.writestr(f"payload-{i}.bin", value)
        cases.append(stream.getvalue())
        for row in self.reports(cases):
            self.assertEqual(row["checker"]["nFatal"], 0)
            self.assertNotIn("PKG-004", [msg["ID"] for msg in row["messages"]])

    def test_single_rendition_mapping_crc(self):
        link = '<links><link rel="mapping" media-type="application/xhtml+xml" href="map.xhtml"/></links>'
        items = changed(book(), CONTROL, '</container>', link + '</container>')
        items["map.xhtml"] = page('<nav epub:type="resource-map"/>',
                                  '<meta name="epub.multiple.renditions.version" content="1.0"/>')
        data = pack(items)
        central = data.rindex(b"PK\x01\x02")
        local = struct.unpack_from("<I", data, central + 42)[0]
        bad = replace_int(replace_int(data, central + 16, "I", 0), local + 14, "I", 0)
        good, damaged = self.reports([data, bad])
        self.assertTrue(good["validation"]["complete"])
        self.assertFalse(damaged["validation"]["complete"])
        self.assertEqual(damaged["validation"]["checks"]["archive"], "partial")
        self.assertIn("PKG-004", [m["ID"] for m in damaged["messages"]])

    def test_streaming_crc(self):
        # Incompressible Deflate data exceeds the packed buffer limit.
        bulk = random.Random(2026).randbytes(3 * 1024 * 1024)
        for compression in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            stream = io.BytesIO(pack(book()))
            with zipfile.ZipFile(stream, "a", compression) as z:
                z.writestr("payload.bin", bulk)
            data = stream.getvalue()
            central = data.rindex(b"PK\x01\x02")
            local = struct.unpack_from("<I", data, central + 42)[0]
            # Both headers agree. Only reading the member detects the bad CRC.
            bad = replace_int(replace_int(data, central + 16, "I", 0), local + 14, "I", 0)
            valid, invalid = self.reports([data, bad])
            self.assertEqual(valid["checker"]["nFatal"], 0)
            self.assertIn("PKG-004", [m["ID"] for m in invalid["messages"]])

    def test_trailing_byte_before_last_xml_delivery(self):
        # Keep the oversized URL in the final partial block. A trailing
        # byte should be detected before that block reaches the XML parser.
        items = book()
        text = items.pop(CHAPTER)
        link = '<a href="' + 'x' * 8193 + '"/>'
        items[CHAPTER] = text.replace('</body>', ' ' * (1024 * 1024) + link + '</body>')
        raw = pack(items)
        for padding in (0, 256 * 1024):
            with self.subTest(padding=padding):
                plain, trailing = self.reports([change_last_stream(raw, padding),
                                                change_last_stream(raw, padding, b"!")])
                self.assertEqual([m["ID"] for m in plain["messages"]], ["LINT-001"])
                self.assertEqual([m["ID"] for m in trailing["messages"]], ["PKG-004"])

    def test_long_chapter_crc(self):
        items = book()
        text = items.pop(CHAPTER)
        items[CHAPTER] = text.replace('</body>', '<p>More text.</p>' * 100000 + '</body>')
        raw = pack(items)
        shortened = [change_last_stream(raw, truncate=n) for n in (1, 512)]
        for report in self.reports(shortened):
            self.assertEqual([m["ID"] for m in report["messages"]], ["PKG-004"])
            self.assertIn("Damaged Deflate stream", report["messages"][0]["message"])
        directory = raw.rindex(b"PK\x01\x02")
        local = struct.unpack_from("<I", raw, directory + 42)[0]
        crc = struct.unpack_from("<I", raw, directory + 16)[0]
        bad = replace_int(replace_int(raw, directory + 16, "I", crc ^ 1), local + 14, "I", crc ^ 1)
        for padding in (0, 256 * 1024):
            with self.subTest(padding=padding):
                valid, damaged = self.reports([change_last_stream(raw, padding), change_last_stream(bad, padding)])
                self.assertEqual(valid["messages"], [])
                self.assertEqual([m["ID"] for m in damaged["messages"]], ["PKG-004"])
                self.assertEqual(damaged["messages"][0]["locations"][0]["path"], CHAPTER)

    def test_large_manifest_fonts(self):
        # Generated dummy bytes, solely for ZIP integrity and signature checks.
        items = book()
        rng = random.Random(123)
        for i in range(4):
            name = f"example{i}.otf"
            item = f'<item id="font{i}" href="{name}" media-type="font/otf"/>'
            items[OPF] = items[OPF].replace("</manifest>", item + "</manifest>")
            items[STYLE] += f'\n@font-face {{font-family: a{i}; src: url("{name}")}}'
            block = rng.randbytes(24 * 1024)
            items["EPUB/" + name] = b"OTTO" + block * (68 + i) + rng.randbytes(320 * 1024)

        data = pack(items)
        directory = data.rindex(b"PK\x01\x02")
        local = struct.unpack_from("<I", data, directory + 42)[0]
        crc, packed, size = struct.unpack_from("<III", data, directory + 16)
        start = local + 30 + sum(struct.unpack_from("<HH", data, local + 26))

        def both(offset, value):
            return replace_int(replace_int(data, directory + 16 + offset, "I", value),
                               local + 14 + offset, "I", value)

        damaged = bytearray(data)
        damaged[start + packed - 9] ^= 16
        cases = [data, both(0, crc ^ 1), damaged, both(8, size - 1), both(8, size + 1)]
        valid, *failures = self.reports(cases)
        self.assertEqual(valid["messages"], [])
        for row in failures:
            self.assertIn("PKG-004", [m["ID"] for m in row["messages"]])

        # Resource completion order must not affect diagnostic order.
        for i in range(4):
            path = f"EPUB/example{i}.otf"
            items[path] = b"FAKE" + items[path][4:]
        invalid = pack(items)
        reports = list(self.reports([invalid] * 3))
        for row in reports:
            self.assertEqual([m["ID"] for m in row["messages"]], ["LINT-101"] * 4)
            self.assertEqual([m["locations"][0]["path"] for m in row["messages"]],
                             [f"EPUB/example{i}.otf" for i in range(4)])

    def test_partial_writes_and_bit_errors(self):
        data = pack(book())
        chunks = [data[:end] for end in range(0, len(data), 31)]
        for row in self.reports(chunks):
            self.assertGreater(row["checker"]["nFatal"], 0)
        randomizer = random.Random(2026)
        variations = []
        for _ in range(192):
            i = randomizer.randrange(len(data))
            variants = bytearray(data)
            variants[i] ^= 1 << randomizer.randrange(8)
            variations.append(variants)
        # Timestamps and unused flags can change without breaking a book.
        # Every mutation should still produce exactly one coherent report.
        for row in self.reports(variations):
            self.assertEqual(len(row["messages"]), sum(row["checker"]["n" + s]
                                                       for s in ("Error", "Fatal", "Warning")))


if __name__ == "__main__":
    unittest.main()
