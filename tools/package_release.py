"""Assemble a portable native download from a clean CMake install.

Only the explicit files below are allowed into the package. The demo is made
from the original synthetic fixture. No local input paths are accepted.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_packages import deb, test_wheel, wheel
from books import book, pack


def copy(src, dest):
    if src.is_symlink() or not src.is_file():
        raise RuntimeError(f"Expected a regular file: {src.name}")
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy(src, dest)


def check(exe, library, sample, version):
    with tempfile.TemporaryDirectory() as work:
        test = Path(work) / "EPUB test – 1.epub"
        shutil.copy(sample, test)
        cmd = [str(exe), "--json", "-", "--", str(test)]
        report = json.loads(subprocess.check_output(cmd, cwd=work))
        if report["messages"] or report["checker"]["checkerVersion"] != "EPUBLint " + version:
            raise RuntimeError("The packaged executable failed its sample check")
        test.write_bytes(b"truncated")
        failure = subprocess.run(cmd, capture_output=True, cwd=work)
        if failure.returncode != 1 or not json.loads(failure.stdout)["checker"]["nFatal"]:
            raise RuntimeError("The packaged executable accepted a broken archive")
        # Loading this in a child lets Windows release the DLL before cleanup.
        probe = """
import ctypes, sys
lib = ctypes.CDLL(sys.argv[1])
lib.epublint_version.restype = ctypes.c_char_p
lib.epublint_advice.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
lib.epublint_advice.restype = ctypes.c_char_p
if (lib.epublint_abi_version() != 1 or lib.epublint_version().decode() != sys.argv[2]
        or not lib.epublint_advice(b"RSC-012", b"es")):
    raise SystemExit("Packaged library and CLI do not match")
"""
        subprocess.run([sys.executable, "-c", probe, str(library), version], check=True)


def assemble(stage, dest, platform):
    windows = platform.startswith("windows")
    apple = platform.startswith("macos")
    cli = "epublint.exe" if windows else "epublint"
    version_line = subprocess.check_output([str(stage / "bin" / cli), "--version"], text=True).strip()
    if not re.fullmatch(r"EPUBLint \d+\.\d+\.\d+", version_line):
        raise RuntimeError("Unexpected executable version")
    version = version_line.split()[1]
    sdk = dest / "sdk"
    copy(stage / "bin" / cli, dest / cli)
    for name in ("LICENSE", "THIRD_PARTY.md"):
        copy(ROOT / name, dest / name)
    for name in ("include/epublint/epublint.h", "include/epublint/epublint.hpp"):
        copy(stage / name, sdk / name)
    # Release builds install one configuration in lib. Keep this list
    # explicit so build caches and local CMake settings stay out of the SDK.
    for config in ("epublintConfig.cmake", "epublintConfigVersion.cmake",
                   "epublintTargets.cmake", "epublintTargets-release.cmake"):
        relative = Path("lib/cmake/epublint") / config
        copy(stage / relative, sdk / relative)
    for name in ("examples/CMakeLists.txt", "examples/check-report.cmake",
                 "examples/validate.c", "examples/validate.cpp", "examples/validate.rs",
                 "bindings/rust/epublint.rs", "bindings/python/epublint/__init__.py",
                 "bindings/python/README.md", "docs/embedding.md", "schema/report-v1.schema.json",
                 "docs/report.md", "docs/validation.md", "docs/accessibility.md"):
        copy(ROOT / name, sdk / name)
    if windows:
        library = sdk / "bin/epublint.dll"
        copy(stage / "bin/epublint.dll", library)
        copy(stage / "lib/epublint_import.lib", sdk / "lib/epublint_import.lib")
    else:
        stem = "libepublint"
        def soname(suffix):
            return f"{stem}{suffix}.dylib" if apple else f"{stem}.so{suffix}"
        library = sdk / "lib" / soname("." + version)
        copy(stage / "lib" / library.name, library)
        for suffix in ("", ".1"):
            (library.parent / soname(suffix)).symlink_to(library.name)
        if apple:
            for binary in (dest / cli, library):
                subprocess.run(["lipo", str(binary), "-verify_arch", "arm64", "x86_64"], check=True)

    sample = dest / "sample.epub"
    sample.write_bytes(pack(book()))
    command = r".\epublint.exe" if windows else "./epublint"
    shell = "PowerShell" if windows else "a terminal"
    guide = f"""{version_line} for {platform}

Open {shell} in the folder containing {cli}. Try the included
synthetic example first. You should see "sample.epub: no errors".

    {command} sample.epub

To check your own EPUB, type {command} followed by a space, drag
the book into the terminal window to insert its path, then press Enter.
Use quotes around paths with spaces. Validation runs locally.

    {command} "My Book.epub"
    {command} --help

If you see "check incomplete", part of the book could not be checked.
Read the findings before publishing, even if the error count is zero.
Use EPUBCheck for final conformance checks.

The executable works by itself. The sdk folder includes C and C++ headers,
a shared library, a CMake package, Python and Rust bindings and examples.
See sdk/docs/embedding.md for instructions.

https://github.com/fortunatebooks/epublint
"""
    (dest / "START HERE.txt").write_text(guide, encoding="utf-8")
    check(dest / cli, library, sample, version)
    print(f"Verified {version_line} for {platform}")
    return library, version


def test_sdk(dest, platform):
    # Build from the copy that will go in the archive. A stale install
    # prefix, a missing import library or the wrong DLL name will fail here.
    with tempfile.TemporaryDirectory() as tmp:
        build = Path(tmp) / "example build"
        config = ["cmake", "-S", dest / "sdk/examples", "-B", build,
                  "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF"]
        if sys.platform == "win32":
            config.extend(["-A", "ARM64" if platform == "windows-arm64" else "x64"])
        subprocess.run(config, check=True)
        subprocess.run(["cmake", "--build", build, "--config", "Release", "--parallel", "1"], check=True)
        subprocess.run(["ctest", "--test-dir", build, "-C", "Release", "--no-tests=error",
                        "--output-on-failure"], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=("linux-x64", "linux-arm64", "macos-universal",
                                             "windows-x64", "windows-arm64"))
    parser.add_argument("--stage", type=Path, default=Path("stage"))
    parser.add_argument("--output", type=Path, default=Path("out"))
    parser.add_argument("--test-sdk", action="store_true", help="Build and run both packaged CMake examples")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    base = args.output / ("epublint-" + args.platform)
    with tempfile.TemporaryDirectory() as work:
        dest = Path(work) / "epublint"
        library, version = assemble(args.stage.resolve(), dest, args.platform)
        if args.test_sdk:
            test_sdk(dest, args.platform)
        test_wheel(wheel(args.output, library, args.platform, version))
        if args.platform.startswith("linux"):
            deb(args.output, dest, args.platform, version)
        if args.platform.startswith("windows"):
            with zipfile.ZipFile(str(base) + ".zip", "w", zipfile.ZIP_DEFLATED) as z:
                for path in sorted(dest.rglob("*")):
                    if path.is_file():
                        z.write(path, path.relative_to(dest))
        else:
            with tarfile.open(str(base) + ".tar.gz", "w:gz") as t:
                t.add(dest, arcname="epublint")


if __name__ == "__main__":
    main()
