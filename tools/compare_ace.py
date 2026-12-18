"""Time fresh CLI runs on a small public corpus. Ace opens a real browser."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import random
import statistics
import subprocess
import sys
import tempfile
import time
from zipfile import ZipFile

from benchmark import binary
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from books import novel, pack
from a11y_samples import comparisons


# tools/pack.py numbering for W3C epub-tests a5cbe27. Restrict Ace input to
# reviewed fixtures. Hash member names and contents independent of zip times.
PUBLIC = {
    10: "c6bca4d16903f271d97bc492d406d4b1ed8634693abb5b3d1cdb0af07bbe408f",
    41: "f222471bcf8a3cdfe045c320acbb0c1b1b01723f3655a081778832441b860b53",
    42: "f52ad91a1408ee9eb7e5fa9816019cb21f20c84473681605f6fda2ce835f80d2",
    106: "ec26e9ba21ae7747c6ce883267c3231e634a52f36a5e9e27f090b62fa99df954",
    107: "077c7a2668bf1660d1c47377cb97dd238e3efba7aa4ba7362a37eda846c8c89f",
    108: "a16979ae59972f6d0a9ade2882259160be0ef2b26c06975ceea2719499a7eb7a",
    109: "d30bee1580e1ac1e82029a5c8cc81633d3d7992b2dafce077dcc3e3a7a31d34b",
    110: "d46e1a2b4301c02e53c9dcf48416be33a092635b9183029ab5b4a71589b12b29",
    111: "c0f45307d9e928f128da12c1d8523181f62f5a018ea9ee6a7ae8c67ec9696017",
    112: "58f6d93b17217739669c301fb1104f5397c08c76784bd554f3fd3f5f54416edd",
    113: "0d78f39d853058d9375760ff2fc21fd78cbe667a61d49e87350a2c5e79ecb7cb",
    114: "42822ea83b05d54ac0d3b9c33285826d592390664076cdc9ffccafaa9aa1d439",
    141: "952cabcacb16791bc09e30ffb38e98166c80ab697446d2aa1daacdd1d55adcd2",
}


def books(folder):
    for number, expected in PUBLIC.items():
        file = folder / f"{number:04d}.epub"
        h = hashlib.sha256()
        with ZipFile(file) as z:
            for name in sorted(z.namelist()):
                h.update(name.encode() + b"\0" + hashlib.sha256(z.read(name)).digest())
        if h.hexdigest() != expected:
            raise ValueError(f"Expected pinned W3C fixture {number}")
        yield f"w3c-{number:04d}", file.read_bytes()
    for name, data in comparisons().items():
        yield name, pack(data)
    yield "novel", pack(novel()[0])


def tree_rss(pid):
    # Never read process arguments. A snapshot can miss short peaks and
    # counts shared mappings in multiple processes.
    table = subprocess.check_output(["ps", "-Ao", "pid,ppid,etime,pcpu,rss,comm"], text=True)
    children = {}
    resident = {}
    for line in table.splitlines()[1:]:
        row = line.split(None, 5)
        if len(row) >= 5:
            child, parent = map(int, row[:2])
            children.setdefault(parent, []).append(child)
            resident[child] = int(row[4])
    total = 0
    pending = [pid]
    while pending:
        child = pending.pop()
        total += resident.get(child, 0)
        pending.extend(children.pop(child, []))
    return total / 1024


def run(cmd, report, ace, sample_rss):
    redirects = [(os.POSIX_SPAWN_OPEN, fd, os.devnull, os.O_WRONLY, 0o600) for fd in (1, 2)]
    total = 0
    start = time.perf_counter_ns()
    pid = os.posix_spawn(cmd[0], cmd, os.environ, file_actions=redirects)
    while True:
        done, status, usage = os.wait4(pid, os.WNOHANG if sample_rss else 0)
        if done:
            break
        total = max(total, tree_rss(pid))
        time.sleep(0.04)
    ms = (time.perf_counter_ns() - start) / 1e6
    code = os.waitstatus_to_exitcode(status)
    if code not in (0, 1) or not report.is_file():
        raise RuntimeError(f"{Path(cmd[0]).name} failed, status {code}")
    data = json.loads(report.read_text(encoding="utf-8"))
    if ace:
        findings = [a["earl:test"]["dct:title"] for group in data["assertions"]
                    for a in group["assertions"]]
        if not data["assertions"] or data["earl:result"]["earl:outcome"] not in ("pass", "fail"):
            raise ValueError("Incomplete Ace result")
    else:
        if (data["checker"]["nFatal"] or data["checker"].get("messagesTruncated")
                or not data["checker"]["accessibility"]):
            raise ValueError("Incomplete EPUBLint result")
        findings = [m["ID"] for m in data["messages"]]
    peak = usage.ru_maxrss / (1024 ** 2 if sys.platform == "darwin" else 1024)
    if sample_rss and not total:
        raise RuntimeError("No RSS snapshot of Ace. Repeat the measurement.")
    return ms, total if sample_rss else peak, sorted(findings)


def measure(name, content, args):
    ace = args.tool == "ace"
    times, rss, findings = [], [], None
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        path = root / "input.epub"
        path.write_bytes(content)
        for i in range(args.rounds + int(ace)):
            output = root / str(i)
            output.mkdir()
            report = output / "report.json"
            if ace:
                cmd = [args.binary, "-s", "-o", str(output), str(path)]
            else:
                cmd = [args.binary, "--accessibility", "--quiet", "--json", str(report), "--", str(path)]
            memory = i == args.rounds
            ms, peak, ids = run(cmd, report, ace, memory)
            if findings is not None and ids != findings:
                raise ValueError(f"Inconsistent findings on {name}")
            findings = ids
            if not memory:
                times.append(ms)
            if (not ace or memory) and peak > 0:
                rss.append(peak)
    return {"input": name, "ms": round(statistics.median(times), 3),
            "rss_mib": round(statistics.median(rss), 3), "findings": findings}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("tool", choices=["ace", "epublint"])
    ap.add_argument("w3c", type=Path, help="W3C tests as packaged by tools/pack.py")
    ap.add_argument("--binary")
    ap.add_argument("--rounds", type=int, default=3)
    args = ap.parse_args()
    if args.rounds < 1 or sys.platform not in ("darwin", "linux"):
        ap.error("Use macOS or Linux with at least one round")
    args.binary = binary(args.binary or args.tool)
    corpus = list(books(args.w3c))
    random.Random(2026).shuffle(corpus)
    for name, content in corpus:
        print(json.dumps(measure(name, content, args)), flush=True)


if __name__ == "__main__":
    main()
