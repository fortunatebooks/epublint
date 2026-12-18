"""Compare trusted ZIP fixtures with borrowed resources. Print aggregate counts only."""
import argparse
from collections import Counter
import ctypes as c
from io import BytesIO
import json
from pathlib import Path
import sys
from zipfile import BadZipFile, ZipFile

from benchmark import input_paths
from check_modes import Library

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from loose import Entry, sources


def unpack(data):
    # Nothing from an archive is written to the file system. Restrict this
    # comparison to fixtures which Python can also read without ambiguity.
    try:
        with ZipFile(BytesIO(data)) as z:
            files = [entry for entry in z.infolist() if not entry.is_dir()]
            if (len(files) > 65535 or sum(e.file_size for e in files) > 128 * 1024 * 1024
                    or any(e.orig_filename != e.filename for e in files)
                    or len({e.filename for e in files}) != len(files)):
                return None
            return sources({entry.filename: z.read(entry) for entry in files})
    except (BadZipFile, RuntimeError, UnicodeError, ValueError, EOFError, OSError):
        return None


def compare(library, paths, flags):
    lib = Library(library)
    stored = lib.lib.epublint_validate_bytes_ex
    stored.restype = c.c_void_p
    stored.argtypes = (c.c_void_p, c.c_void_p, c.c_size_t, c.c_uint32)
    loose = lib.lib.epublint_validate_resources
    loose.restype = c.c_void_p
    loose.argtypes = (c.c_void_p, c.POINTER(Entry), c.c_size_t, c.c_uint32)

    def read(report):
        try:
            if not report or lib.status(report) not in (0, 1):
                raise RuntimeError("Unexpected validation failure")
            return lib.status(report), json.loads(lib.json(report))
        finally:
            lib.release(report)

    session = lib.new()
    if not session:
        raise RuntimeError("Unable to start session")
    stats = Counter()
    try:
        for index, name in enumerate(paths, 1):
            path = Path(name)
            stats["inputs"] += 1
            if path.stat().st_size > 64 * 1024 * 1024:
                stats["skipped_for_size"] += 1
                continue
            data = path.read_bytes()
            rows = unpack(data)
            if rows is None:
                stats["skipped_by_unpacker"] += 1
                continue
            zipped = read(stored(None, data, len(data), flags))
            fresh = read(loose(None, rows, len(rows), flags))
            for _ in range(2):
                actual = read(loose(session, rows, len(rows), flags))
                if actual != fresh:
                    raise RuntimeError(f"Reusing a session changed the report for input {index}")
                stats["session_comparisons"] += 1
            stats["unpacked"] += 1
            stats["same_status"] += zipped[0] == fresh[0]
            stats["same_messages"] += zipped[1]["messages"] == fresh[1]["messages"]
            stats["same_dependencies"] += zipped[1]["dependencies"] == fresh[1]["dependencies"]
            del rows, data
    finally:
        lib.free(session)
    return dict(stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", required=True, type=Path)
    parser.add_argument("--paths", type=argparse.FileType("r", encoding="utf8"), default=sys.stdin)
    parser.add_argument("--accessibility", action="store_true")
    args = parser.parse_args()
    print(json.dumps(compare(args.library, input_paths(args.paths), 6 if args.accessibility else 4),
                     indent=2))
