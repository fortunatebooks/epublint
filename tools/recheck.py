"""Experiment for editors. Remember a small number of entirely clean snapshots."""
import argparse
import ctypes as c
import hashlib
import json
import os
from pathlib import Path
import platform
import stat
import sys
import tempfile

MAX_BOOK = 32 * 1024 * 1024
MAX_ENTRIES = 512
MARKER = b"EPUBLint experiment v1\n"
NAME = "epublint-clean-v1"


def cache_file(folder):
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    info = folder.lstat()
    if not stat.S_ISDIR(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
        raise ValueError("Choose a private directory with no links")
    if os.name == "posix" and (info.st_mode & 0o077 or info.st_uid != os.getuid()):
        raise ValueError("The cache must belong to you and use private permissions (0700)")
    return folder / NAME


def load(path, *, clearing=False):
    try:
        info = path.lstat()
    except FileNotFoundError:
        return []
    if (not stat.S_ISREG(info.st_mode) or info.st_nlink != 1
            or getattr(info, "st_file_attributes", 0) & 0x400
            or (os.name == "posix" and (info.st_mode & 0o077 or info.st_uid != os.getuid()))):
        raise ValueError("The cache file must be private, regular and unlinked")
    limit = len(MARKER) + 32 * (MAX_ENTRIES + 1)
    with path.open("rb") as stream:
        stored = stream.read(limit + 1)
    if clearing and stored.startswith(MARKER):
        return []  # A recognizable but damaged cache can still be removed.
    body, checksum = stored[:-32], stored[-32:]
    if (not body.startswith(MARKER) or len(stored) > limit or (len(body) - len(MARKER)) % 32
            or hashlib.sha256(body).digest() != checksum):
        raise ValueError("Unrecognized or damaged cache. Choose a new directory")
    return [body[i:i + 32] for i in range(len(MARKER), len(body), 32)]


def save(path, entries):
    body = MARKER + b"".join(entries[-MAX_ENTRIES:])
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        temp = Path(f.name)
        try:
            f.write(body + hashlib.sha256(body).digest())
            f.close()
            os.replace(temp, path)
        finally:
            temp.unlink(missing_ok=True)


def reusable(code, payload):
    # An old-format or unfinished check cannot establish a clean snapshot.
    coverage = payload.get("validation", {})
    checker = payload["checker"]
    return (code == 0 and payload.get("schemaVersion") == 1 and coverage.get("status") == 0
            and coverage.get("complete") is True and not payload["messages"]
            and not checker.get("messagesTruncated")
            and not any(checker[k] for k in ("nFatal", "nError", "nWarning")))


def review(library, books, path, entries):
    # The library must be a trusted, self-contained release build. The file
    # must remain stable while loading, just like the rest of the application.
    library = library.resolve(strict=True)
    stamp = hashlib.sha256(b"EPUBLint complete default checks v1\0")
    stamp.update((sys.platform + "/" + platform.machine()).encode() + b"\0")
    with library.open("rb") as f:
        for block in iter(lambda: f.read(65536), b""):
            stamp.update(block)
    engine = c.CDLL(str(library))
    ptr = c.c_void_p

    def bind(name, result, *params):
        fn = getattr(engine, "epublint_" + name)
        fn.argtypes, fn.restype = params, result
        return fn

    check = bind("validate_bytes", ptr, ptr, ptr, c.c_size_t)
    status = bind("status", c.c_int, ptr)
    export = bind("json", c.c_char_p, ptr)
    free = bind("report_free", None, ptr)
    worst = 0
    original = entries[:]
    for index, name in enumerate(books, 1):
        if not name.is_file():
            raise ValueError("Expected a regular EPUB file")
        with name.open("rb") as stream:
            data = stream.read(MAX_BOOK + 1)
        if len(data) > MAX_BOOK:
            raise ValueError("Use the native validator for archives larger than 32 MiB")
        # Hash exactly the immutable bytes passed to the engine, even if an
        # editor has saved another revision to the same file in the meantime.
        key = hashlib.sha256(stamp.digest() + hashlib.sha256(data).digest()).digest()
        if key in entries:
            entries.remove(key)
            entries.append(key)
            print(json.dumps({"index": index, "reusedCleanResult": True, "status": 0}))
            continue
        report = check(None, data, len(data))
        try:
            raw = export(report) if report else None
            if not raw:
                raise ValueError("Could not produce a report")
            payload = json.loads(raw)
            code = status(report)
            if reusable(code, payload):
                entries.append(key)
                del entries[:-MAX_ENTRIES]
            print(json.dumps({"index": index, "reusedCleanResult": False, "status": code,
                              "report": payload}))
            worst = max(worst, code)
        finally:
            free(report)
    if entries != original:
        save(path, entries)
    return worst


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", type=Path)
    parser.add_argument("--cache-dir", type=Path, required=True, help="Private trusted directory")
    parser.add_argument("--clear", action="store_true", help="Remove the experiment's cache file")
    parser.add_argument("books", nargs="*", type=Path)
    args = parser.parse_args()
    try:
        if args.clear:
            if args.books or args.library:
                parser.error("Pass only --clear and --cache-dir")
            if not args.cache_dir.exists():
                return 0
            path = cache_file(args.cache_dir)
            load(path, clearing=True)
            path.unlink(missing_ok=True)
            return 0
        if not args.library or not args.books:
            parser.error("Supply a trusted --library and at least one EPUB")
        path = cache_file(args.cache_dir)
        entries = load(path)
        return review(args.library, args.books, path, entries)
    except (ValueError, OSError, AttributeError) as e:
        parser.error(str(e))


if __name__ == "__main__":
    sys.exit(main())
