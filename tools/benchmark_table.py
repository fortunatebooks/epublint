"""Recompute a three-way comparison from benchmark.py --raw or its median CSV."""
import argparse
import csv
import json
import math
from pathlib import Path
import statistics

from benchmark import results
from compare import parse_oracle, rejected


TOOLS = ("epublint", "epubcheck", "epubveri")
COLUMNS = ["input"] + [f"{tool}_{key}" for tool in TOOLS
                       for key in ("wall_ms", "peak_rss_mib", "exit", "cpu_ms")]


def medians(rows):
    """Require the same number of completed runs for every book and tool."""
    if not rows:
        raise ValueError("No books to compare")
    repeats = len(rows[0]["epublint"])
    out = []
    for i, row in enumerate(rows, 1):
        book = {}
        for name in TOOLS:
            runs = row[name]
            if len(runs) != repeats or not runs:
                raise ValueError(f"Missing measurements for {name} on input {i}")
            for wall, rss, code, cpu in runs:
                if (not all(math.isfinite(n) and n >= 0 for n in (wall, rss, cpu))
                        or rss == 0 or code not in (0, 1) or code != runs[0][2]):
                    raise ValueError(f"Invalid or inconsistent measurement for {name} on input {i}")
            wall, rss, _, cpu = map(statistics.median, zip(*runs))
            book[name] = [(wall, rss, runs[0][2], cpu)]
        out.append(book)
    return out


def write_csv(books, out):
    writer = csv.writer(out, lineterminator="\n")
    writer.writerow(COLUMNS)
    for i, book in enumerate(books, 1):
        writer.writerow([i] + [v for name in TOOLS for v in book[name][0]])


def read_csv(source):
    reader = csv.reader(source)
    if next(reader, []) != COLUMNS:
        raise ValueError("Expected the three-tool median CSV header")
    for i, record in enumerate(reader, 1):
        if len(record) != len(COLUMNS) or record[0] != str(i):
            raise ValueError(f"Expected all columns for input {i} in order")
        row = {}
        for name, pos in zip(TOOLS, range(1, len(COLUMNS), 4)):
            wall, rss, code, cpu = record[pos:pos + 4]
            row[name] = [(float(wall), float(rss), int(code), float(cpu))]
        yield row


def verify(books, oracle):
    reports, _ = parse_oracle(oracle)
    if len(reports) != len(books):
        raise ValueError("Reference reports and measurements have different lengths")
    for i, (book, report) in enumerate(zip(books, reports), 1):
        if book["epubcheck"][0][2] != rejected(report):
            raise ValueError(f"EPUBCheck CLI and library verdicts differ on input {i}")


def table(stats):
    if not stats["books"]:
        return "No inputs in this group."
    lines = ["| Metric | EPUBLint | EPUBCheck | epubveri |", "| --- | ---: | ---: | ---: |"]
    for key, label in [("wall_ms", "time (ms)"), ("peak_rss_mib", "peak RSS (MiB)"),
                       ("cpu_ms", "CPU time (ms)")]:
        for stat, prefix in [("median", "Median"), ("p95", "p95")]:
            cells = [f"{stats[key][tool][stat]:.3f}" for tool in TOOLS]
            lines.append(f"| {prefix} {label} | " + " | ".join(cells) + " |")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="Raw measurements or a .csv of per-book medians")
    parser.add_argument("--csv", type=Path, help="Write all per-book medians without paths to a new CSV")
    parser.add_argument("--oracle", type=Path, help="Verify every EPUBCheck exit code against Oracle.java output")
    parser.add_argument("--first", type=int, default=1, help="First input to summarize, numbered from 1")
    parser.add_argument("--last", type=int, help="Last input to summarize, inclusive")
    args = parser.parse_args()
    try:
        with args.input.open(encoding="utf8", newline="") as source:
            rows = list(read_csv(source)) if args.input.suffix.lower() == ".csv" else json.load(source)
        books = medians(rows)
        if args.oracle:
            with args.oracle.open(encoding="utf8") as source:
                verify(books, source)
        last = len(books) if args.last is None else args.last
        if not 1 <= args.first <= last <= len(books):
            parser.error("Input numbers must form a nonempty range within the data")
        if args.csv:
            with args.csv.open("x", encoding="utf8", newline="") as out:
                write_csv(books, out)
    except (OSError, KeyError, TypeError, ValueError, IndexError, csv.Error) as error:
        parser.error(str(error))
    groups = results(books[args.first - 1:last], TOOLS, 1, None)
    for scope, heading in [("all", "All inputs"), ("same_verdict", "All three agreed"),
                           ("all_exit_zero", "All three returned zero")]:
        stats = groups[scope]
        print(f"### {heading} ({stats['books']})\n")
        print(table(stats), end="\n\n")


if __name__ == "__main__":
    main()
