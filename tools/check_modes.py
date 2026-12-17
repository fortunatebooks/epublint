"""Check batch reports against the C ABI with and without a live editing session."""
import argparse
import ctypes as c
import json
from pathlib import Path
import subprocess
import sys

from benchmark import binary, input_paths


class Library:
    def __init__(self, path):
        self.lib = c.CDLL(str(path.resolve()))
        ptr = c.c_void_p

        def bind(name, result, *args):
            fn = getattr(self.lib, "epublint_" + name)
            fn.argtypes = args
            fn.restype = result
            return fn

        self.new = bind("session_new", ptr)
        self.free = bind("session_free", None, ptr)
        self.check = bind("validate_bytes", ptr, ptr, ptr, c.c_size_t)
        self.check_file = bind("validate_file", ptr, ptr, c.c_char_p)
        self.json = bind("json", c.c_char_p, ptr)
        self.release = bind("report_free", None, ptr)
        self.hits = bind("cache_hits", c.c_uint32, ptr)
        self.status = bind("status", c.c_int, ptr)

    def compare(self, report, reference, rejected, index, mode):
        try:
            if not report or self.status(report) not in (0, 1):
                raise RuntimeError(f"Validation failed for input {index} in {mode}")
            if self.json(report) != reference:
                raise RuntimeError(f"Report mismatch for input {index} in {mode}")
            if self.status(report) != int(rejected):
                raise RuntimeError(f"Status mismatch for input {index} in {mode}")
            return self.hits(report)
        finally:
            self.release(report)


def compare_modes(cli, lib, paths, jobs):
    session = lib.new()
    if not session:
        raise RuntimeError("Could not allocate a session")
    reused, total_hits = 0, 0
    try:
        for offset in range(0, len(paths), 16):
            books = paths[offset:offset + 16]
            result = subprocess.run([cli, "--json", "-", "--jobs", str(jobs), "--", *books],
                                    capture_output=True)
            lines = result.stdout.splitlines()
            if result.returncode not in (0, 1) or len(lines) != len(books):
                raise RuntimeError(f"CLI batch failed at input {offset + 1}")
            rejected = False
            for index, (path, reference) in enumerate(zip(books, lines), offset + 1):
                counts = json.loads(reference)["checker"]
                failed = counts["nFatal"] + counts["nError"] > 0
                rejected |= failed
                # Keep the session across different inputs to expose stale facts.
                try:
                    data = Path(path).read_bytes()
                except OSError:
                    raise RuntimeError(f"Could not read input {index}") from None
                lib.compare(lib.check(None, data, len(data)), reference, failed, index, "stateless bytes")
                lib.compare(lib.check(session, data, len(data)), reference, failed, index, "session bytes")
                del data
                hits = lib.compare(lib.check_file(session, path.encode("utf8")),
                                   reference, failed, index, "session file")
                reused += hits > 0
                total_hits += hits
            if result.returncode != int(rejected):
                raise RuntimeError(f"Batch status mismatch at input {offset + 1}")
    finally:
        lib.free(session)
    return {"books": len(paths), "reports_compared": 3 * len(paths),
            "repeated_books_with_hits": reused, "repeat_hits": total_hits}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--paths", type=argparse.FileType("r", encoding="utf8"), default=sys.stdin)
    ap.add_argument("--epublint", default="epublint")
    ap.add_argument("--library", type=Path, required=True)
    ap.add_argument("--jobs", type=int, default=1)
    args = ap.parse_args()
    if not 1 <= args.jobs <= 64:
        ap.error("--jobs must be in the range 1 to 64")
    result = compare_modes(binary(args.epublint), Library(args.library), input_paths(args.paths), args.jobs)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
