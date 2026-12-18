"""Verify report v1 over a local corpus. Only aggregate results go to stdout."""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import sys

from jsonschema import Draft202012Validator

from benchmark import binary, input_paths


SCHEMA = Path(__file__).resolve().parents[1] / "schema/report-v1.schema.json"
FLAGS = ("--excerpts", "--accessibility", "--dependencies")


def check(data, flags):
    result = data["validation"]
    checker = data["checker"]
    totals = {key.upper(): checker.get("n" + key, 0) for key in ("Fatal", "Error", "Warning", "Review")}
    seen = Counter(m["severity"] for m in data["messages"])
    if any(n > totals[k] for k, n in seen.items()):
        return "sample exceeds totals"
    if bool(checker.get("messagesTruncated")) != (sum(totals.values()) > len(data["messages"])):
        return "message counts"
    if result["status"] != int(bool(totals["FATAL"] or totals["ERROR"])):
        return "status"
    stopped = any(s in ("partial", "skipped") for s in result["checks"].values())
    if result["complete"] != (not stopped and not totals["FATAL"]):
        return "completion"
    if not result["complete"] and not data["messages"]:
        return "missing explanation for an incomplete check"
    if bool(flags & 2) != bool(checker.get("accessibility")):
        return "accessibility option"
    if not (flags & 1) and any("excerpt" in p for m in data["messages"] for p in m["locations"]):
        return "unrequested excerpts"
    if bool(flags & 4) != ("dependencies" in data):
        return "dependency option"
    if flags & 4:
        graph = data["dependencies"]
        if not result["complete"] and not graph.get("truncated"):
            return "partial dependency graph"
        if any(index >= len(graph["paths"]) for edge in graph["links"] for index in edge):
            return "dependency index"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--paths", type=argparse.FileType("r", encoding="utf8"), default=sys.stdin)
    ap.add_argument("--epublint", default="epublint")
    ap.add_argument("--all-options", action="store_true", help="Check all eight flag combinations")
    args = ap.parse_args()
    cli = binary(args.epublint)
    paths = input_paths(args.paths)
    schema = json.loads(SCHEMA.read_text(encoding="utf8"))
    Draft202012Validator.check_schema(schema)
    validator = Draft202012Validator(schema)
    counts = Counter()
    for flags in range(8 if args.all_options else 1):
        options = [f for i, f in enumerate(FLAGS) if flags & (1 << i)]
        for offset in range(0, len(paths), 16):
            chunk = paths[offset:offset + 16]
            proc = subprocess.run([cli, "--jobs", "1", "--json", "-", *options, "--", *chunk],
                                  capture_output=True)
            lines = proc.stdout.splitlines()
            if proc.returncode not in (0, 1) or len(lines) != len(chunk):
                raise SystemExit(f"Batch failed at input {offset + 1}, flags {flags}")
            highest = 0
            for index, line in enumerate(lines, offset + 1):
                # Schema errors can contain book text. Avoid printing the offending value.
                try:
                    data = json.loads(line)
                except ValueError:
                    raise SystemExit(f"Invalid JSON at input {index}, flags {flags}") from None
                error = next(validator.iter_errors(data), None)
                reason = f"schema rule {error.validator}" if error else check(data, flags)
                if reason:
                    raise SystemExit(f"Check failed at input {index}, flags {flags} ({reason})")
                highest = max(highest, data["validation"]["status"])
                counts["reports"] += 1
                counts["complete"] += data["validation"]["complete"]
                counts["sampled"] += data["checker"].get("messagesTruncated", False)
            if highest != proc.returncode:
                raise SystemExit(f"Batch status mismatch at input {offset + 1}, flags {flags}")
    print(json.dumps(dict(books=len(paths), **counts), indent=2))


if __name__ == "__main__":
    main()
