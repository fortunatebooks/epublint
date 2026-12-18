"""Compare error verdicts and diagnostic categories without publishing any book data."""
from collections import Counter
import argparse
import json
import subprocess
import sys

from benchmark import binary, input_paths


def parse_oracle(source):
    reports, times = [], []
    for row in source:
        nanos, raw = row.rstrip("\r\n").split("\t")
        if int(nanos) < 0:
            raise ValueError("EPUBCheck failed while checking a book")
        times.append(int(nanos))
        reports.append(Counter(raw.split(",")) if raw else Counter())
    return reports, times


def run(cmd, count):
    p = subprocess.run(cmd, capture_output=True, timeout=300)
    if p.returncode not in (0, 1):
        raise RuntimeError(f"Checker failed with status {p.returncode} on batch of {count}")
    return p.stdout


class LintFindings(Counter):
    """Retain the uncapped verdict even when the JSON message list is a sample."""

    def __init__(self, result):
        super().__init__(f"{m['severity']}:{m['ID']}" for m in result["messages"])
        checker = result["checker"]
        self.truncated = checker.get("messagesTruncated", False)
        self.rejected = bool(checker["nError"] or checker["nFatal"])


def read_reports(cmd, paths, rust):
    reports = []
    for offset in range(0, len(paths), 16):
        books = paths[offset:offset + 16]
        if rust:
            args = [arg for book in books for arg in ("-i", book)]
            raw = run([cmd, "--format", "json", *args], len(books))
            for result in json.loads(raw)["inputs"]:
                reports.append(Counter(f"{m['severity'].upper()}:{m['code']}" for m in result["items"]
                                       if m["severity"] in ("error", "fatal", "warning")))
        else:
            raw = run([cmd, "--json", "-", "--", *books], len(books))
            for line in raw.splitlines():
                reports.append(LintFindings(json.loads(line)))
        if len(reports) != offset + len(books):
            raise RuntimeError("Number of returned reports does not match number of inputs")
    return reports


def rejected(report):
    if isinstance(report, LintFindings):
        return report.rejected
    return any(key.startswith(("ERROR:", "FATAL:")) for key in report)


def compare(reference, actual, *, differences=False):
    if len(reference) != len(actual):
        raise ValueError("Expected one reference row for each input in the same order")
    missed, extra = Counter(), Counter()
    counts = dict(books=len(reference), truncated_reports=0, reference_rejections=0, checker_rejections=0,
                  false_positives=0, false_negatives=0, same_verdict=0, same_severity_and_id_set=0,
                  same_counts_by_severity_and_id=0)
    if differences:
        counts["differences"] = []
    for number, (ref, got) in enumerate(zip(reference, actual), 1):
        a, b = rejected(ref), rejected(got)
        counts["reference_rejections"] += a
        counts["checker_rejections"] += b
        counts["false_positives"] += b and not a
        counts["false_negatives"] += a and not b
        counts["same_verdict"] += a == b
        truncated = getattr(got, "truncated", False) or getattr(ref, "truncated", False)
        if differences and (truncated or ref != got or a != b):
            # Keep the mapping to paths local. A capped list can't tell us what's missing.
            row = dict(input_number=number, reference_rejected=a, checker_rejected=b, truncated=truncated)
            if not truncated:
                row.update(missing=dict(ref - got), extra=dict(got - ref))
            counts["differences"].append(row)
        if truncated:
            counts["truncated_reports"] += 1
            continue  # Set and count comparisons require complete diagnostic lists.
        counts["same_severity_and_id_set"] += ref.keys() == got.keys()
        counts["same_counts_by_severity_and_id"] += ref == got
        missed.update(ref.keys() - got.keys())
        extra.update(got.keys() - ref.keys())
    return {**counts, "books_missing_code": dict(missed.most_common()),
            "books_with_extra_code": dict(extra.most_common())}


def package_version(path):
    """Group a test corpus by the declared OPF version, independently of either verdict."""
    from io import BytesIO
    import xml.etree.ElementTree as xml
    from zipfile import BadZipFile, ZipFile
    from zlib import error as DeflateError

    # This is a label for known test data, outside timed runs. Avoid extracting
    # publications or including their paths or titles in the results.
    unknown = "unclassified"
    try:
        with ZipFile(path) as archive:
            with archive.open("META-INF/container.xml") as stream:
                container = xml.fromstring(stream.read(128 * 1024))
            versions = set()
            for root in container.iter("{urn:oasis:names:tc:opendocument:xmlns:container}rootfile"):
                if root.get("media-type") != "application/oebps-package+xml":
                    continue
                with archive.open(root.attrib["full-path"]) as stream:
                    first = BytesIO(stream.read(64 * 1024))
                _, package = next(xml.iterparse(first, events=("start",)))
                if package.tag != "{http://www.idpf.org/2007/opf}package":
                    return unknown
                versions.add(package.get("version"))
            if versions == {"2.0"}:
                return "2.0"
            if versions == {"3.0"}:
                return "3.0"
    except (BadZipFile, DeflateError, EOFError, LookupError, OSError, RuntimeError,
            StopIteration, ValueError, xml.ParseError):
        pass
    return unknown


def by_version(reference, actual, versions):
    if len(versions) != len(reference) or len(versions) != len(actual):
        raise ValueError("Expected one version label per input")
    groups = {}
    for version, ref, got in zip(versions, reference, actual):
        expected, measured = groups.setdefault(version, ([], []))
        expected.append(ref)
        measured.append(got)
    return {key: compare(*rows) for key, rows in groups.items()}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--epublint", default="epublint")
    ap.add_argument("--by-version", action="store_true",
                    help="Break down a trusted test corpus by declared OPF version")
    ap.add_argument("--differences", action="store_true",
                    help="Include one-based input numbers, verdicts and per-code count differences")
    ap.add_argument("--require-verdict-match", action="store_true",
                    help="Fail if EPUBLint and EPUBCheck disagree on whether any book has errors")
    ap.add_argument("--epubveri", help="Optional path to an external epubveri CLI")
    ap.add_argument("--paths", type=argparse.FileType("r", encoding="utf8"), default=sys.stdin)
    ap.add_argument("--oracle", type=argparse.FileType("r", encoding="utf8"), required=True,
                    help="Output of tools/Oracle.java for these exact inputs")
    args = ap.parse_args()
    paths = input_paths(args.paths)
    ref, _ = parse_oracle(args.oracle)
    versions = [package_version(p) for p in paths] if args.by_version else None

    def run_comparison(command, rust=False):
        actual = read_reports(binary(command), paths, rust)
        result = compare(ref, actual, differences=args.differences)
        if versions is not None:
            result["by_version"] = by_version(ref, actual, versions)
        return result

    result = {"epublint": run_comparison(args.epublint)}
    if args.epubveri:
        result["epubveri"] = run_comparison(args.epubveri, rust=True)
    print(json.dumps(result, indent=2, sort_keys=True))
    if args.require_verdict_match and result["epublint"]["same_verdict"] != len(paths):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
