"""Build platform packages from the same verified CLI and library as the SDK."""
from base64 import urlsafe_b64encode
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
PROJECT = "https://github.com/fortunatebooks/epublint"
TAGS = {
    "windows-x64": "win_amd64",
    "windows-arm64": "win_arm64",
    "macos-universal": "macosx_13_0_universal2",
    "linux-x64": "manylinux_2_35_x86_64",
    "linux-arm64": "manylinux_2_35_aarch64",
}


def check_linux(path):
    # Release runners use Ubuntu 22.04 with GCC 12. Avoid advertising that
    # baseline if a host upgrade adds dependencies or newer symbol versions.
    deps = subprocess.check_output(["readelf", "--dynamic", path], text=True)
    found = set(re.findall(r"Shared library: \[(.*?)\]", deps))
    allowed = {"libc.so.6", "libstdc++.so.6", "libgcc_s.so.1", "libm.so.6", "libpthread.so.0",
               "ld-linux-x86-64.so.2", "ld-linux-aarch64.so.1"}
    if not found or found - allowed:
        raise RuntimeError(f"Check Linux dependencies for {path.name}: {sorted(found)}")
    versions = subprocess.check_output(["readelf", "--version-info", path], text=True)
    for symbol, maximum in [("GLIBC", (2, 35)), ("GLIBCXX", (3, 4, 30)), ("CXXABI", (1, 3, 13))]:
        for item in re.findall(r"\b" + symbol + r"_([\d.]+)", versions):
            if tuple(map(int, item.split("."))) > maximum:
                raise RuntimeError(f"Unexpected {symbol} version {item}")


def wheel(output, library, platform, version):
    dist = f"epublint-{version}.dist-info"
    tag = "py3-none-" + TAGS[platform]
    package = output / f"epublint-{version}-{tag}.whl"
    if platform.startswith("windows"):
        # /MT is part of the Windows build contract. A Python installation
        # on a clean machine may not have the MSVC C++ runtime.
        if re.search(rb"(?i)(?:msvcp|vcruntime|concrt|vcomp)\d+[^\0/]*?\.dll", library.read_bytes()):
            raise RuntimeError("Expected a statically linked MSVC runtime")
    if platform.startswith("linux"):
        check_linux(library)
    name = ("epublint.dll" if platform.startswith("windows") else
            "libepublint.dylib" if platform.startswith("macos") else "libepublint.so")
    metadata = f"""Metadata-Version: 2.4
Name: epublint
Version: {version}
Summary: Check EPUB 2 and EPUB 3 publications locally with the native EPUBLint engine
License-Expression: MIT
License-File: LICENSE
License-File: THIRD_PARTY.md
Requires-Python: >=3.9
Project-URL: Source, {PROJECT}
Project-URL: Documentation, {PROJECT}/blob/v{version}/docs/integrations.md
Description-Content-Type: text/markdown

{(ROOT / "bindings/python/README.md").read_text(encoding="utf-8")}
"""
    files = {
        "epublint/__init__.py": (ROOT / "bindings/python/epublint/__init__.py").read_bytes(),
        "epublint/report-v1.schema.json": (ROOT / "schema/report-v1.schema.json").read_bytes(),
        "epublint/" + name: library.read_bytes(),
        dist + "/METADATA": metadata.encode(),
        dist + "/WHEEL": f"Wheel-Version: 1.0\nGenerator: epublint\nRoot-Is-Purelib: false\nTag: {tag}\n".encode(),
        dist + "/licenses/LICENSE": (ROOT / "LICENSE").read_bytes(),
        dist + "/licenses/THIRD_PARTY.md": (ROOT / "THIRD_PARTY.md").read_bytes(),
    }
    record = []
    with ZipFile(package, "w", ZIP_DEFLATED) as archive:
        for filename, data in files.items():
            digest = urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode()
            record.append(f"{filename},sha256={digest},{len(data)}\n")
            entry = ZipInfo(filename)
            entry.create_system = 3
            entry.external_attr = (0o100755 if filename == "epublint/" + name else 0o100644) << 16
            archive.writestr(entry, data, ZIP_DEFLATED)
        record.append(f"{dist}/RECORD,,\n")
        listing = ZipInfo(dist + "/RECORD")
        listing.create_system = 3
        listing.external_attr = 0o100644 << 16
        archive.writestr(listing, "".join(record), ZIP_DEFLATED)
    return package


def test_wheel(package):
    with tempfile.TemporaryDirectory() as folder:
        target = Path(folder)
        subprocess.run([sys.executable, "-m", "pip", "--isolated", "--disable-pip-version-check",
                        "install", "--no-index", "--no-deps", "--target", target, package.resolve()],
                       check=True, cwd=target)
        if (target / "epublint/report-v1.schema.json").read_bytes() != (ROOT / "schema/report-v1.schema.json").read_bytes():
            raise SystemExit("Installed schema differs from the source distribution")
        # Isolated Python, no inherited PYTHONPATH or previously installed epublint.
        script = ROOT / "tests/python_binding.py"
        subprocess.run([sys.executable, "-I", "-c",
                        "import runpy,sys; sys.path[:0]=sys.argv[1:3]; p=sys.argv[3]; "
                        "sys.argv=[p]; runpy.run_path(p,run_name='__main__')",
                        target, script.parent, script], check=True, cwd=target)


def deb(output, dest, platform, version):
    exe = dest / "epublint"
    check_linux(exe)
    arch = {"linux-x64": "amd64", "linux-arm64": "arm64"}[platform]
    if subprocess.check_output(["dpkg", "--print-architecture"], text=True).strip() != arch:
        raise RuntimeError("Build the Debian package on the matching architecture")
    package = output / f"epublint_{version}-1_{arch}.deb"
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp) / "package"
        control = base / "DEBIAN"
        docs = base / "usr/share/doc/epublint"
        binary = base / "usr/bin/epublint"
        for folder in (control, docs, binary.parent):
            folder.mkdir(parents=True)
        shutil.copy(exe, binary)
        binary.chmod(0o755)
        data = base / "usr/share/epublint"
        data.mkdir()
        shutil.copy(ROOT / "schema/report-v1.schema.json", data)
        (docs / "copyright").write_bytes((ROOT / "LICENSE").read_bytes() + b"\n"
                                         + (ROOT / "THIRD_PARTY.md").read_bytes())
        (control / "control").write_text(f"""Package: epublint
Version: {version}-1
Section: text
Priority: optional
Architecture: {arch}
Maintainer: EPUBLint contributors <fortunatebooks@users.noreply.github.com>
Homepage: {PROJECT}
Depends: libc6 (>= 2.35), libstdc++6 (>= 12), libgcc-s1
Description: Fast offline EPUB validator
 Check EPUB 2 and EPUB 3 publications and report findings as text or JSON.
""", encoding="utf-8")
        for directory in [base, *base.rglob("*")]:
            if directory.is_dir():
                directory.chmod(0o755)
            elif directory != binary:
                directory.chmod(0o644)
        subprocess.run(["dpkg-deb", "--root-owner-group", "--build", base, package], check=True)
        extracted = Path(tmp) / "test"
        subprocess.run(["dpkg-deb", "-x", package, extracted], check=True)
        installed = extracted / "usr/share/epublint/report-v1.schema.json"
        if installed.read_bytes() != (ROOT / "schema/report-v1.schema.json").read_bytes():
            raise SystemExit("Debian package schema differs from the source distribution")
        subprocess.run([extracted / "usr/bin/epublint", dest / "sample.epub"], check=True)
