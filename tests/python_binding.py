"""Exercise both a source checkout and a wheel installed in an empty environment."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Event
import copy
import sys
import tempfile
from unittest.mock import patch
import unittest

from books import CHAPTER, NAV, book, changed, encrypted, pack
from loose import write

library = Path(sys.argv.pop(1)).resolve() if len(sys.argv) > 1 else None
if library:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "bindings/python"))

from epublint import Validator, validate


class PythonAPI(unittest.TestCase):
    def test_inputs(self):
        class StrangeBytes(bytes):
            def __len__(self):
                return 100000000

        with tempfile.TemporaryDirectory() as folder, Validator(library) as session:
            root = Path(folder)
            draft = root / "Test 文"
            path = root / "Édition.epub"
            data = book()
            archive = pack(data)
            path.write_bytes(archive)
            write(draft, data)
            first = validate(path, library=library)
            self.assertIs(first.complete, True)
            protected = session.validate_bytes(pack(encrypted()))
            self.assertTrue(protected.valid)
            self.assertIs(protected.complete, False)
            self.assertIs(session.validate_bytes(b"PK").complete, False)
            self.assertTrue(first.valid)
            self.assertEqual(first.messages, [])
            self.assertEqual(first.report["checker"]["checkerVersion"], "EPUBLint " + session.version)
            for buf in (archive, bytearray(archive), memoryview(archive), StrangeBytes(archive)):
                self.assertEqual(session.validate_bytes(buf).report, first.report)
            self.assertGreater(session.validate(path).cache_hits, 0)
            session.reset()
            self.assertEqual(session.validate(path).cache_hits, 0)
            self.assertTrue(session.validate_directory(draft).valid)
            with Validator(library) as other:
                self.assertIs(other._lib, session._lib)
            # The UTF-8 chapter after a zero byte must not silently disappear.
            embedded = dict(data)
            embedded[CHAPTER] = data[CHAPTER].encode() + b"\0extra"
            self.assertFalse(session.validate_resources(embedded).valid)
            result = session.validate_resources(data, dependencies=True)
            self.assertTrue(result.valid)
            self.assertIn(CHAPTER, result.report["dependencies"]["paths"])
            bad = changed(data, NAV, "#start", "#strat")
            report = session.validate_resources(bad, excerpts=True)
            self.assertEqual(report.status, 1)
            self.assertIn("strat", str(report.messages))
            self.assertIn("excerpt", str(report.messages))
            self.assertFalse(session.validate_bytes(b"").valid)
            self.assertEqual(session.validate(root / "gone.epub").status, 2)
            self.assertTrue(session.validate(path, accessibility=True).report["checker"]["accessibility"])
            self.assertTrue(first.valid)
        session.close()
        with self.assertRaises(RuntimeError):
            session.validate_bytes(archive)
        with self.assertRaises(RuntimeError):
            session.reset()

    def test_concurrent_close(self):
        with Validator(library) as session, ThreadPoolExecutor(max_workers=2) as pool:
            entered, release, closing = Event(), Event(), Event()
            original = session._lib.epublint_validate_bytes_ex

            def blocked(*args):
                entered.set()
                if not release.wait(5):
                    raise TimeoutError()
                return original(*args)

            def close():
                closing.set()
                session.close()

            with patch.object(session._lib, "epublint_validate_bytes_ex", blocked):
                result = pool.submit(session.validate_bytes, pack(book()))
                self.assertTrue(entered.wait(5))
                final = pool.submit(close)
                self.assertTrue(closing.wait(5))
                self.assertFalse(final.done())
                release.set()
                final.result(timeout=5)
                self.assertTrue(result.result(timeout=5).valid)

    def test_safety(self):
        with Validator(library) as session:
            for method, arg, error in [
                (session.validate, "name\0.epub", ValueError),
                (session.validate_resources, {"x\0y": b""}, ValueError),
                (session.validate_bytes, 12, TypeError),
                (session.validate, b"x", TypeError),
            ]:
                with self.assertRaises(error):
                    method(arg)
            for make_copy in (copy.copy, copy.deepcopy):
                with self.assertRaises(TypeError):
                    make_copy(session)
            for method, arg in [(session.validate, "file.epub"), (session.validate_bytes, b"PK"),
                                (session.validate_directory, "book"), (session.validate_resources, {})]:
                for opts in ({"excerpts": "false"}, {"accessibility": 1}, {"dependencies": None}):
                    with self.assertRaises(TypeError):
                        method(arg, **opts)
            with self.assertRaises(TypeError):
                session.validate_bytes(b"", typo=True)
            data = [pack(book()), b"PK"] * 20
            with ThreadPoolExecutor(max_workers=2) as pool:
                self.assertEqual([r.status for r in pool.map(session.validate_bytes, data)], [0, 1] * 20)


if __name__ == "__main__":
    unittest.main()
