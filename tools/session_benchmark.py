"""Compare stateless checks with single-chapter edits through the public ABI."""
import argparse
import ctypes as c
import json
import math
from pathlib import Path
import statistics
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from loose import Entry, sources, write
from books import novel, pack


def benchmark(path, pair, rounds, expected_hits, mode="archive"):
    lib = c.CDLL(str(path.resolve()))

    def bind(name, returns, *args):
        fn = getattr(lib, "epublint_" + name)
        fn.argtypes = args
        fn.restype = returns
        return fn

    ptr = c.c_void_p
    session_new = bind("session_new", ptr)
    session_free = bind("session_free", None, ptr)
    if mode == "resources":
        validate = bind("validate_resources", ptr, ptr, c.POINTER(Entry), c.c_size_t, c.c_uint32)
        def check(session, data):
            return validate(session, data, len(data), 0)
    elif mode == "directory":
        validate = bind("validate_directory", ptr, ptr, c.c_char_p, c.c_uint32)
        def check(session, data):
            return validate(session, data, 0)
    else:
        validate = bind("validate_bytes", ptr, ptr, ptr, c.c_size_t)
        def check(session, data):
            return validate(session, data, len(data))
    get_json = bind("json", c.c_char_p, ptr)
    free = bind("report_free", None, ptr)
    hits = bind("cache_hits", c.c_uint32, ptr)
    status = bind("status", c.c_int, ptr)
    session = session_new()
    if not session:
        raise RuntimeError("Could not allocate an EPUBLint session")

    def measure(handle, data, count):
        begin = time.perf_counter_ns()
        report = check(handle, data)
        elapsed = (time.perf_counter_ns() - begin) / 1e6
        try:
            if not report or status(report) != 0:
                raise RuntimeError(f"Unexpected validation failure: {get_json(report)!r}")
            if hits(report) != count:
                raise RuntimeError(f"Expected {count} cache hits, saw {hits(report)}")
            encoded = get_json(report)
            if not encoded or json.loads(encoded)["messages"]:
                raise RuntimeError(f"Unexpected report: {encoded!r}")
            return elapsed, encoded
        finally:
            free(report)

    try:
        first_ms, first = measure(session, pair[0], 0)
        if first != measure(None, pair[0], 0)[1]:
            raise RuntimeError("Initial results differ")
        times = {"stateless": [], "edit": []}
        for i in range(rounds):
            # Every incremental call sees one changed chapter. Alternate which
            # mode goes first to spread any scheduling effects across modes.
            book = pair[(i + 1) % 2]
            reports = []
            modes = [("stateless", None, 0), ("edit", session, expected_hits)]
            for mode, handle, count in modes[::1 if i % 2 else -1]:
                elapsed, report = measure(handle, book, count)
                times[mode].append(elapsed)
                reports.append(report)
            if reports[0] != reports[1]:
                raise RuntimeError("A cached check changed the report")
        return {"initial_session_ms": first_ms, "reused_per_edit": expected_hits,
                **{mode: {"median_ms": statistics.median(values),
                          "p95_ms": sorted(values)[math.ceil(0.95 * rounds) - 1]}
                   for mode, values in times.items()}}
    finally:
        session_free(session)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path, help="EPUBLint .so, .dylib or .dll")
    parser.add_argument("--mode", choices=("archive", "directory", "resources"), default="archive")
    parser.add_argument("--rounds", type=int, default=101)
    parser.add_argument("--chapters", type=int, default=100)
    parser.add_argument("--paragraphs", type=int, default=60)
    parser.add_argument("--write", type=Path, help="Write both generated exports to a new directory")
    args = parser.parse_args()
    if args.rounds < 1 or not 1 <= args.chapters <= 300 or not 1 <= args.paragraphs <= 100:
        parser.error("Use at least 1 round, 1–300 chapters and 1–100 paragraphs")
    data = novel(args.chapters, args.paragraphs)
    pair = tuple(map(pack, data))
    if args.write:
        args.write.mkdir(parents=True)
        for name, value in zip(["original.epub", "revision.epub"], pair):
            (args.write / name).write_bytes(value)
    output = {"rounds": args.rounds, "chapters": args.chapters,
              "paragraphs_per_chapter": args.paragraphs,
              "shared_css_bytes": len(data[0]["EPUB/style.css"])}
    if args.mode == "archive":
        output["archive_bytes"] = len(pair[0])
    else:
        output["resource_bytes"] = sum(len(value.encode() if isinstance(value, str) else value)
                                       for value in data[0].values())
    output["mode"] = args.mode
    with tempfile.TemporaryDirectory() as temp:
        if args.mode == "resources":
            pair = tuple(map(sources, data))
        if args.mode == "directory":
            folders = [Path(temp) / str(i) for i in range(2)]
            for folder, content in zip(folders, data):
                write(folder, content)
            pair = tuple(str(path).encode() for path in folders)
        output.update(benchmark(args.library, pair, args.rounds, args.chapters + 1, args.mode))
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
