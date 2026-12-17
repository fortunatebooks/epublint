"""Measure stateless library checks and EPUBCheck calls in long-lived processes."""
import argparse
import io
import json
import math
import os
from pathlib import Path
import random
import statistics
import subprocess
import sys
import time

from benchmark import input_paths
from check_modes import Library
from compare import parse_oracle, rejected


def measure_native(lib, paths):
    times, verdicts = [], []
    for i, path in enumerate(paths, 1):
        name = path.encode("utf8")
        start = time.perf_counter_ns()
        handle = lib.check_file(None, name)
        elapsed = time.perf_counter_ns() - start
        try:
            if not handle or lib.status(handle) not in (0, 1):
                raise RuntimeError(f"Library failed on input {i}")
            times.append(elapsed)
            verdicts.append(bool(lib.status(handle)))
        finally:
            lib.release(handle)
    return times, verdicts


def measure_java(classes, jar, paths):
    command = ["java", "-Xmx384m", "-XX:ActiveProcessorCount=1", "-XX:+UseSerialGC",
               "-Djava.awt.headless=true", "-Djavax.xml.accessExternalDTD=",
               "-Djavax.xml.accessExternalSchema=", "-cp", os.pathsep.join([str(classes), str(jar)]),
               "Oracle"]
    run = subprocess.run(command, input="".join(p + "\n" for p in paths).encode("utf8"),
                         capture_output=True)
    if run.returncode:
        raise RuntimeError(f"Java exited with {run.returncode}. Check the classpath and EPUBCheck JAR.")
    reports, times = parse_oracle(io.StringIO(run.stdout.decode("utf8")))
    if len(times) != len(paths):
        raise RuntimeError("EPUBCheck returned an unexpected number of reports")
    return times, list(map(rejected, reports))


def summarize(nanos):
    ms = sorted(t / 1e6 for t in nanos)
    return {"median_ms": statistics.median(ms), "p95_ms": ms[math.ceil(0.95 * len(ms)) - 1],
            "total_s": sum(ms) / 1000}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--library", type=Path, required=True, help="EPUBLint shared library")
    ap.add_argument("--classes", type=Path, required=True, help="Directory containing compiled Oracle.class")
    ap.add_argument("--jar", type=Path, required=True, help="EPUBCheck binary release JAR")
    ap.add_argument("--paths", type=argparse.FileType("r", encoding="utf8"), default=sys.stdin)
    ap.add_argument("--seed", type=int, default=2026)
    ap.add_argument("--warmup", type=int, default=20)
    args = ap.parse_args()
    if args.warmup < 0:
        ap.error("Use zero or more warmup checks")
    paths = input_paths(args.paths)
    random.Random(args.seed).shuffle(paths)
    warm = [paths[i % len(paths)] for i in range(args.warmup)]
    results = {"books": len(paths), "seed": args.seed, "warmup": len(warm)}
    times, expected = measure_java(args.classes, args.jar, warm + paths)
    results["epubcheck"] = summarize(times[len(warm):])
    times, actual = measure_native(Library(args.library), warm + paths)
    results["epublint"] = summarize(times[len(warm):])
    results["same_verdict"] = sum(x == y for x, y in zip(expected[len(warm):], actual[len(warm):]))
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
