"""Compare fresh EPUB validator processes on macOS or Linux, optionally including EPUBCheck."""
import argparse
import json
import math
import os
from pathlib import Path
import random
import shutil
import statistics
import subprocess
import sys
import time


def input_paths(source):
    paths = [p for p in source.read().splitlines() if p]
    if not paths or not all(Path(s).is_file() for s in paths):
        raise SystemExit("Expected one readable book path per line")
    return [str(Path(p).resolve()) for p in paths]


def binary(name):
    value = shutil.which(name)
    if not value:
        raise SystemExit(f"Executable not found: {name}")
    return str(Path(value).resolve())


def measure(argv):
    # Avoid fork() inheriting the Python driver's high water mark. wait4 returns
    # the specific child, unlike the cumulative RUSAGE_CHILDREN maximum.
    redirections = [(os.POSIX_SPAWN_OPEN, fd, os.devnull, os.O_WRONLY, 0o600) for fd in (1, 2)]
    begin = time.perf_counter_ns()
    pid = os.posix_spawn(argv[0], argv, os.environ, file_actions=redirections)
    _, status, usage = os.wait4(pid, 0)
    elapsed = (time.perf_counter_ns() - begin) / 1e6
    code = os.waitstatus_to_exitcode(status)
    rss = usage.ru_maxrss / (1024 ** 2 if sys.platform == "darwin" else 1024)
    if code not in (0, 1) or rss <= 0:
        raise RuntimeError(f"{Path(argv[0]).name} returned {code}, peak RSS {rss} MiB")
    return elapsed, rss, code, (usage.ru_utime + usage.ru_stime) * 1000


def summarize(rows, indexes):
    report = {"books": len(indexes)}
    if not indexes:
        return report
    for metric, index in [("wall_ms", 0), ("peak_rss_mib", 1), ("cpu_ms", 3)]:
        group = report[metric] = {}
        paired = {}
        for name in rows[indexes[0]]:
            series = [statistics.median(m[index] for m in rows[i][name]) for i in indexes]
            paired[name] = series
            values = sorted(series)
            group[name] = {
                "median": statistics.median(values), "p95": values[math.ceil(len(values) * 0.95) - 1],
                "max": max(values), "mean": statistics.mean(values)
            }
            if index == 0:
                group[name]["sum"] = sum(values)
        baseline = paired.pop("epublint")
        for name, other in paired.items():
            # Preserve the original two-tool JSON keys for existing scripts.
            suffix = "" if name == "epubveri" else "_vs_" + name
            group["epublint_lower" + suffix] = sum(x < y for x, y in zip(baseline, other))
            # Very short runs can fit inside one CPU accounting tick.
            if min(baseline) > 0:
                group["ratio_of_medians" + suffix] = statistics.median(other) / statistics.median(baseline)
                group["median_paired_ratio" + suffix] = statistics.median(
                    y / x for x, y in zip(baseline, other))
    return report


def check_gate(report):
    """Require a win on both complete and comparable-verdict samples."""
    failures = []
    for scope in ("all", "same_verdict"):
        group = report[scope]
        if not group["books"]:
            failures.append(f"No books in {scope}")
            continue
        for metric in ("wall_ms", "peak_rss_mib"):
            a = group[metric]["epublint"]
            for name in ("epubveri", "epubcheck"):
                if name not in group[metric]:
                    continue
                b = group[metric][name]
                for statistic in ("median", "p95"):
                    if a[statistic] >= b[statistic]:
                        failures.append(f"{scope} {metric} {statistic} vs {name}: "
                                        f"{a[statistic]:.3f} >= {b[statistic]:.3f}")
    return failures


def results(rows, versions, rounds, seed):
    """Use the same input subset for every tool in each comparison."""
    same, clean = [], []
    for i, row in enumerate(rows):
        codes = set()
        for runs in row.values():
            if len(set(m[2] for m in runs)) != 1:
                raise RuntimeError("A validator gave inconsistent exit codes")
            codes.add(runs[0][2])
        if len(codes) == 1:
            same.append(i)
            if codes == {0}:
                clean.append(i)
    return {"versions": versions, "rounds": rounds, "seed": seed,
            "all": summarize(rows, range(len(rows))),
            "same_verdict": summarize(rows, same),
            "all_exit_zero" if "epubcheck" in versions else "both_exit_zero": summarize(rows, clean)}


def epubcheck(java, jar):
    # The official CLI writes JSON to stdout with --json -. Keep the same
    # JVM, JAR and options for the version probe and for every timed launch.
    base = [binary(java), "-Djava.awt.headless=true", "-Djavax.xml.accessExternalDTD=",
            "-Djavax.xml.accessExternalSchema=", "-jar", str(jar.resolve(strict=True))]
    return base + ["--json", "-"], base + ["--version"]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--epublint", default="epublint")
    ap.add_argument("--epubveri", default="epubveri")
    ap.add_argument("--epubcheck-jar", type=Path,
                    help="Include a fresh JVM per book using the official EPUBCheck distribution")
    ap.add_argument("--java", default="java", help="Java executable for --epubcheck-jar")
    ap.add_argument("--progress-every", type=int, default=0, metavar="N",
                    help="Log progress to stderr every N inputs per round")
    ap.add_argument("--paths", type=argparse.FileType("r", encoding="utf8"), default=sys.stdin)
    ap.add_argument("--rounds", type=int, default=3)
    ap.add_argument("--seed", type=int, default=2026)
    ap.add_argument("--require-win", action="store_true",
                    help="Fail unless median and p95 time and RSS are lower on all and same-verdict books")
    ap.add_argument("--raw", type=Path, help="Optional new file for ordinal-only measurements")
    args = ap.parse_args()
    if sys.platform not in ("darwin", "linux") or args.rounds < 1:
        ap.error("Use macOS or Linux with at least one round")
    if args.raw and args.raw.exists():
        ap.error("Choose a new file for --raw")
    if args.progress_every < 0:
        ap.error("Use a nonnegative interval for --progress-every")
    paths = input_paths(args.paths)
    commands = {"epublint": [binary(args.epublint), "--json", "-", "--"],
                "epubveri": [binary(args.epubveri), "--format", "json", "-i"]}
    probes = {name: [cmd[0], "--version"] for name, cmd in commands.items()}
    if args.epubcheck_jar:
        if not args.epubcheck_jar.is_file():
            ap.error("Expected a readable EPUBCheck JAR")
        commands["epubcheck"], probes["epubcheck"] = epubcheck(args.java, args.epubcheck_jar)
    rng = random.Random(args.seed)
    rows = [{k: [] for k in commands} for _ in paths]
    # Warm the executable filesystem cache without reusing a process.
    versions = {}
    for name, probe in probes.items():
        version = subprocess.run(probe, check=True, capture_output=True, text=True)
        # Java can also print environment settings on stderr. Keep only the
        # checker version banner so those settings never reach the report.
        lines = (version.stdout + "\n" + version.stderr).splitlines()
        banner = next((line.strip() for line in lines
                       if line.strip().lower().startswith(name + " ")), None)
        if not banner:
            ap.error(f"Could not identify {name} from its version banner")
        versions[name] = banner
    indexes = list(range(len(paths)))
    order = list(commands)
    for round_number in range(args.rounds):
        rng.shuffle(indexes)
        for count, i in enumerate(indexes, 1):
            rng.shuffle(order)
            for name in order:
                rows[i][name].append(measure(commands[name] + [paths[i]]))
            if args.progress_every > 0 and count % args.progress_every == 0:
                print(f"Round {round_number + 1}/{args.rounds}, {count}/{len(paths)}", file=sys.stderr)
        print(f"Finished round {round_number + 1}/{args.rounds}", file=sys.stderr)
    if args.raw:
        with args.raw.open("x") as out:
            json.dump(rows, out)
    report = results(rows, versions, args.rounds, args.seed)
    if args.require_win:
        report["gate_failures"] = check_gate(report)
    print(json.dumps(report, indent=2))
    if report.get("gate_failures"):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
