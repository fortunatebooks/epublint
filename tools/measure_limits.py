"""Build synthetic books and measure fresh-process time and peak RSS on macOS or Linux."""
import argparse
import json
from pathlib import Path
import random
import statistics
import subprocess
import sys
import tempfile

from benchmark import binary, measure

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from books import CHAPTER, CONTROL, OPF, book, changed, pack, page


def samples():
    """Each case has an expected finding or an explicit expectation of a clean check."""
    yield "short-file", b"PK", "PKG-008"
    data = book()
    yield "missing-package", pack({k: v for k, v in data.items() if k != OPF}), "OPF-002"
    yield "control-limit", pack({**data, CONTROL: b" " * (4 * 1024**2 + 1)}), "LINT-001"
    yield "xml-depth", pack({**data, CHAPTER: page("<div>" * 255 + "</div>" * 255)}), "LINT-001"
    yield "many-findings", pack({**data, CHAPTER: page('<p id="start"/>' + '<p colspan="2"/>' * 25000)}), "RSC-005"
    for count in (500, 50000, 200000):
        body = "".join(f'<p id="m{i}">Line</p>\n' for i in range(count))
        yield f"ids-{count}", pack(changed(data, CHAPTER, "</body>", body + "</body>")), None
    del body
    links = '<a href="#start">Go</a>'
    yield "local-links", pack(changed(data, CHAPTER, "</body>", links * 100000 + "</body>")), None
    yield "forward-links", pack(changed(data, CHAPTER, "<body>", "<body>" + links * 100000)), None
    yield "record-limit", pack(changed(data, CHAPTER, "</body>", links * 500001 + "</body>")), "LINT-001"
    yield "forward-limit", pack(changed(data, CHAPTER, "<body>", "<body>" + links * 500001)), "LINT-001"
    text = "<p>" + "sample text " * 85 + "</p>\n"
    yield "prose-4MiB", pack(changed(data, CHAPTER, "</body>", text * 4096 + "</body>")), None
    yield "prose-32MiB", pack(changed(data, CHAPTER, "</body>", text * 32768 + "</body>")), None


def verify(name, command, expected):
    result = subprocess.run(command, capture_output=True, timeout=60)
    if result.returncode != int(expected is not None):
        raise RuntimeError(f"{name} exited {result.returncode}")
    report = json.loads(result.stdout)
    messages = report["messages"]
    codes = [m["ID"] for m in messages]
    counts = report["checker"]
    if (expected and expected not in codes) or (not expected and codes):
        raise RuntimeError(f"Unexpected report for {name}, got {codes[:4]}")
    if name == "many-findings" and not (
            counts["nError"] == 25000 and counts.get("messagesTruncated") and len(codes) == 1000):
        raise RuntimeError("The diagnostic sample or total changed")
    return {"status": result.returncode, "details": len(messages),
            "errors": counts["nError"], "fatal": counts["nFatal"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--epublint", default="epublint")
    parser.add_argument("--previous", help="Optional older EPUBLint executable to compare on the same inputs")
    parser.add_argument("--rounds", type=int, default=7)
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("Use at least one round")
    if sys.platform not in ("darwin", "linux"):
        parser.error("This measurement needs macOS or Linux wait4 peak RSS units")
    programs = {"current": binary(args.epublint)}
    if args.previous:
        programs["previous"] = binary(args.previous)
    result = {"rounds": args.rounds,
              "versions": {key: subprocess.check_output([exe, "--version"], text=True).strip()
                           for key, exe in programs.items()},
              "cases": {}}
    rng = random.Random(2026)
    with tempfile.TemporaryDirectory() as temp:
        for name, data, expected in samples():
            path = Path(temp) / f"{name}.epub"
            path.write_bytes(data)
            output = result["cases"][name] = {}
            commands = {key: [exe, "--json", "-", str(path)] for key, exe in programs.items()}
            for key, command in commands.items():
                output[key] = verify(name, command, expected)
            rows = {key: [] for key in programs}
            for _ in range(args.rounds):
                order = list(programs)
                rng.shuffle(order)
                for key in order:
                    row = measure(commands[key])
                    if row[2] != output[key]["status"]:
                        raise RuntimeError(f"Inconsistent status for {name}")
                    rows[key].append(row)
            for key, values in rows.items():
                for index, metric in ((0, "wall_ms"), (1, "peak_rss_mib"), (3, "cpu_ms")):
                    output[key][metric] = round(statistics.median(r[index] for r in values), 3)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
