"""Assemble the Node package and VS Code extension without fetching npm dependencies."""
import argparse
import gzip
import hashlib
from io import BytesIO
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
JS = ROOT / "bindings/js"
EXT = ROOT / "integrations/vscode"
PROJECT = "https://github.com/fortunatebooks/epublint"


def encode(value):
    return (json.dumps(value, indent=2) + "\n").encode()


def npm(package, version, files):
    info = {
        "name": "epublint",
        "version": version,
        "license": "MIT",
        "description": "Check EPUB 2 and EPUB 3 publications locally using WebAssembly",
        "repository": {"type": "git", "url": "git+" + PROJECT + ".git"},
        "homepage": PROJECT,
        "main": "index.cjs",
        "types": "index.d.ts",
        "engines": {"node": ">=20"},
        "keywords": ["epub", "validation", "accessibility", "webassembly"],
    }
    entries = {**files, "package.json": encode(info), "index.d.ts": (JS / "index.d.ts").read_bytes(),
               "README.md": (JS / "README.md").read_bytes()}
    # The GitHub Action checks the exact archive hash before extracting it.
    with gzip.GzipFile(filename="", mode="wb", fileobj=package, mtime=0) as compressed:
        with tarfile.open(mode="w", fileobj=compressed, format=tarfile.USTAR_FORMAT) as tar:
            for name, data in sorted(entries.items()):
                item = tarfile.TarInfo("package/" + name)
                item.size = len(data)
                tar.addfile(item, BytesIO(data))


def vsix(package, version, files):
    info = json.loads((EXT / "package.json").read_text(encoding="utf-8"))
    info["version"] = version
    entries = {**files, "package.json": encode(info),
               "read.cjs": (ROOT / "integrations/read.cjs").read_bytes()}
    for name in ("README.md", "extension.cjs", "check.cjs"):
        entries[name] = (EXT / name).read_bytes()
    types = """<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="json" ContentType="application/json"/>
  <Default Extension="cjs" ContentType="application/javascript"/>
  <Default Extension="vsixmanifest" ContentType="text/xml"/>
  <Default Extension="md" ContentType="text/markdown"/>
  <Default Extension="txt" ContentType="text/plain"/>
  <Override PartName="/extension/LICENSE" ContentType="text/plain"/>
</Types>"""
    manifest = f"""<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011"
 xmlns:d="http://schemas.microsoft.com/developer/vsx-schema-design/2011">
  <Metadata>
    <Identity Language="en-US" Id="epublint" Version="{version}" Publisher="fortunatebooks"/>
    <DisplayName>EPUBLint</DisplayName>
    <Description xml:space="preserve">{info['description']}</Description>
    <Tags>epub,validation,accessibility</Tags>
    <Categories>Linters</Categories>
    <GalleryFlags>Public</GalleryFlags>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="{info['engines']['vscode']}"/>
      <Property Id="Microsoft.VisualStudio.Code.ExtensionKind" Value="ui"/>
      <Property Id="Microsoft.VisualStudio.Services.Links.Source" Value="{PROJECT}"/>
    </Properties>
    <License>extension/LICENSE</License>
  </Metadata>
  <Installation><InstallationTarget Id="Microsoft.VisualStudio.Code"/></Installation>
  <Dependencies/>
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.License" Path="extension/LICENSE" Addressable="true"/>
  </Assets>
</PackageManifest>"""
    combined = {"extension.vsixmanifest": manifest, "[Content_Types].xml": types}
    combined.update({"extension/" + name: data for name, data in entries.items()})
    with ZipFile(package, "w") as archive:
        for name, data in combined.items():
            archive.writestr(ZipInfo(name), data, ZIP_DEFLATED)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "out")
    parser.add_argument("--build", type=Path, default=ROOT / "build-web")
    parser.add_argument("--update-pin", action="store_true",
                        help="Update the GitHub Action lock after reviewing a new engine")
    args = parser.parse_args()
    version = re.search(r"project\(epublint VERSION ([0-9.]+) ", (ROOT / "CMakeLists.txt").read_text())[1]
    portable = args.build / "portable"
    files = {"index.cjs": (JS / "index.cjs").read_bytes(),
             "report-v1.schema.json": (ROOT / "schema/report-v1.schema.json").read_bytes(),
             "engine.cjs": (portable / "epublint-engine.js").read_bytes(),
             "LICENSE": (ROOT / "LICENSE").read_bytes(),
             "NOTICES.txt": (portable / "NOTICES.txt").read_bytes()}
    args.output.mkdir(parents=True, exist_ok=True)
    archive = args.output.resolve() / "epublint-node.tgz"
    extension = args.output.resolve() / "epublint.vsix"
    with archive.open("wb") as f:
        npm(f, version, files)
    vsix(extension, version, files)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    print(f"Node package {version} SHA-256", digest)
    pin = ROOT / "integrations/action/release.json"
    expected = {"version": version, "sha256": digest}
    if not args.update_pin and json.loads(pin.read_text()) != expected:
        raise SystemExit("The GitHub Action does not pin this Node archive. Review and run with --update-pin.")
    with tempfile.TemporaryDirectory() as tmp:
        target = Path(tmp)
        subprocess.run([shutil.which("npm") or "npm", "install", "--offline", "--no-fund",
                        "--no-audit", "--ignore-scripts", "--no-package-lock", archive],
                       cwd=target, check=True)
        subprocess.run(["node", ROOT / "tests/node.cjs", target / "node_modules/epublint",
                        args.build.resolve(), version], cwd=target, check=True)
        subprocess.run(["node", ROOT / "tests/action.cjs", archive, args.build, version, digest], check=True)
        with ZipFile(extension) as z:
            z.extractall(target)
        subprocess.run(["node", ROOT / "tests/vscode.cjs", target / "extension", args.build], check=True)
    if args.update_pin:
        pin.write_bytes(encode(expected))


if __name__ == "__main__":
    main()
