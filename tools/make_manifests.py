"""Write a source archive and submission files for this exact release. No uploads."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
PROJECT = "https://github.com/fortunatebooks/epublint"
IDENTIFIER = "FortunateBooks.EPUBLint"
SCHEMA = "1.12.0"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def winget(folder, version, output):
    base = f"{PROJECT}/releases/download/v{version}"
    installers = "InstallerType: zip\nNestedInstallerType: portable\nCommands:\n- epublint\nInstallers:\n"
    for arch in ("x64", "arm64"):
        file = folder / f"epublint-windows-{arch}.zip"
        with ZipFile(file) as archive:
            if archive.namelist().count("epublint.exe") != 1:
                raise ValueError("Expected exactly one epublint.exe at archive root.")
        installers += f"""- Architecture: {arch}
  NestedInstallerFiles:
  - RelativeFilePath: epublint.exe
    PortableCommandAlias: epublint
  InstallerUrl: {base}/{file.name}
  InstallerSha256: {digest(file).upper()}
"""
    locale = f"""PackageLocale: en-US
Publisher: Fortunate Books
PublisherUrl: https://github.com/fortunatebooks
PublisherSupportUrl: {PROJECT}/issues
PackageName: EPUBLint
PackageUrl: {PROJECT}
License: MIT
LicenseUrl: {PROJECT}/blob/v{version}/LICENSE
ShortDescription: Check EPUB 2 and EPUB 3 books offline and report issues as text or JSON.
Moniker: epublint
Tags:
- ebook
- epub
- validator
ReleaseNotesUrl: {PROJECT}/releases/tag/v{version}
"""
    files = [("", "version", "DefaultLocale: en-US\n"), (".installer", "installer", installers),
             (".locale.en-US", "defaultLocale", locale)]
    for suffix, kind, body in files:
        output[f"manifests/f/FortunateBooks/EPUBLint/{version}/{IDENTIFIER}{suffix}.yaml"] = (
            f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.{kind}.{SCHEMA}.schema.json\n\n"
            f"PackageIdentifier: {IDENTIFIER}\nPackageVersion: {version}\n{body}"
            f"ManifestType: {kind}\nManifestVersion: {SCHEMA}\n")


def homebrew(folder, version, source, output):
    # Supply pinned sources to FetchContent without a networked build step.
    deps = (ROOT / "cmake/Dependencies.cmake").read_text(encoding="utf-8")
    packages = re.findall(r"FetchContent_Declare\((\w+)\s+URL (https://\S+)\s+URL_HASH SHA256=([a-f0-9]{64})\)", deps)
    if {name for name, _, _ in packages} != {"expat", "libdeflate", "utf8proc", "zlib"}:
        raise ValueError("Check the dependency list before generating the formula.")
    resources = "".join(f'''
  resource "{name}" do
    url "{url}"
    sha256 "{sha}"
  end
''' for name, url, sha in packages)
    output["Formula/epublint.rb"] = f'''class Epublint < Formula
  desc "Check EPUB 2 and EPUB 3 books offline"
  homepage "{PROJECT}"
  url "{PROJECT}/releases/download/v{version}/{source.name}"
  sha256 "{digest(source)}"
  license "MIT"

  depends_on "cmake" => :build
{resources}
  def install
    args = resources.map do |res|
      directory = buildpath/"vendor"/res.name
      res.stage directory
      "-DFETCHCONTENT_SOURCE_DIR_#{{res.name.upcase}}=#{{directory}}"
    end
    system "cmake", "-S", ".", "-B", "build", "-DEPUBLINT_BUILD_TESTS=OFF",
                    "-DEPUBLINT_LTO=ON", *args, *std_cmake_args
    system "cmake", "--build", "build"
    system "cmake", "--install", "build"
  end

  test do
    assert_equal "EPUBLint #{{version}}", shell_output("#{{bin}}/epublint --version").strip
    (testpath/"incomplete.epub").write "PK"
    assert_match "FATAL", shell_output("#{{bin}}/epublint incomplete.epub", 1)
  end
end
'''
    output["Casks/epublint.rb"] = f'''cask "epublint" do
  version "{version}"
  sha256 "{digest(folder / 'epublint-macos-app.zip')}"

  url "{PROJECT}/releases/download/v#{{version}}/epublint-macos-app.zip"
  name "EPUBLint"
  desc "Drag-and-drop EPUB validator"
  homepage "{PROJECT}"

  depends_on macos: ">= :ventura"

  app "EPUBLint.app"

  zap trash: "~/Library/Preferences/com.bookshiftstudio.epublint.plist"
end
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path, help="Folder with final Windows ZIPs and notarized Mac app ZIP")
    args = parser.parse_args()
    version = re.search(r"project\(epublint VERSION ([0-9.]+) ", (ROOT / "CMakeLists.txt").read_text())[1]
    if subprocess.run(["git", "diff", "--quiet", "HEAD", "--"], cwd=ROOT).returncode:
        raise SystemExit("Commit the reviewed source before creating the manifests.")
    source = args.assets.resolve() / f"epublint-source-{version}.tar.gz"
    subprocess.run(["git", "archive", "--format=tar.gz", f"--prefix=epublint-{version}/",
                    "--output", source, "HEAD"], cwd=ROOT, check=True)
    files = {}
    homebrew(args.assets, version, source, files)
    winget(args.assets, version, files)
    with ZipFile(args.assets / "epublint-packaging.zip", "w") as archive:
        for name, data in files.items():
            archive.writestr(ZipInfo(name), data, ZIP_DEFLATED)


if __name__ == "__main__":
    main()
