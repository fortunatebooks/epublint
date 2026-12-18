"""Build clients with a trusted older SDK, then swap just the runtime on macOS or Linux."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from books import NAV, book, changed, pack


APPLE = sys.platform == "darwin"
LIBRARY = "libepublint.1.dylib" if APPLE else "libepublint.so.1"
RPATH = "-Wl,-rpath," + ("@loader_path" if APPLE else "$ORIGIN")
CLIENTS = ("client-c", "client-cpp", "client-rust")
CASES = (("ready", 0), ("broken", 1), ("short", 1), ("missing", 2))


def exports(library):
    opts = ["-gU"] if APPLE else ["-D", "--defined-only"]
    table = subprocess.check_output(["nm", *opts, library], text=True)
    names = {line.split()[-1].lstrip("_") for line in table.splitlines() if line.strip()}
    names = {name for name in names if name.startswith("epublint_")}
    if "epublint_abi_version" not in names:
        raise SystemExit("Missing EPUBLint ABI symbol")
    return names


def build(folder, sdk):
    examples = sdk / "examples"
    common = ["-I", sdk / "include", "-L", sdk / "lib", RPATH, "-lepublint"]
    subprocess.run(["cc", "-std=c11", examples / "validate.c", *common, "-o", CLIENTS[0]],
                   cwd=folder, check=True)
    subprocess.run(["c++", "-std=c++2b", examples / "validate.cpp", *common, "-o", CLIENTS[1]],
                   cwd=folder, check=True)
    subprocess.run(["rustc", "--edition=2021", examples / "validate.rs", "-L", "native=" + str(sdk / "lib"),
                    "-C", "link-arg=" + RPATH, "-o", CLIENTS[2]], cwd=folder, check=True)


def hashes(folder):
    return [hashlib.sha256((folder / client).read_bytes()).digest() for client in CLIENTS]


def exercise(folder, library):
    # Rename into place. Overwriting a previously loaded dylib in place can
    # leave a stale code signature in the macOS kernel's file cache.
    temp = folder / "next"
    shutil.copyfile(library, temp)
    temp.replace(folder / LIBRARY)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("LD_", "DYLD_"))}
    versions = set()
    for client in CLIENTS:
        for name, expected in CASES:
            proc = subprocess.run([folder / client, name + ".epub"], cwd=folder, env=env,
                                  capture_output=True, timeout=20)
            if proc.returncode != expected:
                raise SystemExit(f"{client} failed on {name} with status {proc.returncode}")
            if name == "broken" and b"RSC-012" not in proc.stdout:
                raise SystemExit(f"{client} did not report the missing fragment")
            if client != "client-c":
                versions.add(json.loads(proc.stdout)["checker"]["checkerVersion"])
    if len(versions) != 1:
        raise SystemExit("Clients used different runtimes")
    return versions.pop()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("sdk", type=Path, help="A previous release's unpacked sdk directory")
    ap.add_argument("library", type=Path, help="The new shared library")
    ap.add_argument("--version", required=True, help="Expected version of the new library, e.g. 0.9.0")
    args = ap.parse_args()
    if not APPLE and not sys.platform.startswith("linux"):
        ap.error("Use a macOS or Linux SDK on its matching platform")
    sdk = args.sdk.resolve()
    old = sdk / "lib" / LIBRARY
    removed = exports(old) - exports(args.library)
    if removed:
        raise SystemExit("Missing symbols: " + ", ".join(sorted(removed)))
    with TemporaryDirectory() as tmp:
        folder = Path(tmp)
        ready = book()
        (folder / "ready.epub").write_bytes(pack(ready))
        (folder / "broken.epub").write_bytes(pack(changed(ready, NAV, "#start", "#typo")))
        (folder / "short.epub").write_bytes(b"PK")
        build(folder, sdk)
        baseline = hashes(folder)
        before = exercise(folder, old)
        after = exercise(folder, args.library)
        if baseline != hashes(folder) or before == after or after != "EPUBLint " + args.version:
            raise SystemExit("Expected unchanged clients and a different, matching runtime")
        print(f"{before} to {after}. Retained all public symbols. "
              f"{len(CLIENTS)} unchanged clients passed {len(CASES)} cases each.")


if __name__ == "__main__":
    main()
