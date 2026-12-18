# Building a release

Work from a clean, reviewed commit. Use fresh staging and output folders.
Only source files tracked by Git and the explicitly named build products
belong in a release. Keep signing credentials on the signing machine.

## Native packages

The [native workflow](../.github/workflows/downloads.yml) builds and tests
the CLI, libraries and optional Mac app. It installs into `stage` and runs
`python tools/package_release.py PLATFORM`. The script builds a portable
archive, a wheel and, on Linux, a Debian package. It installs the wheel in
an empty directory and runs the Python tests against that copy.

The signing steps below happen **after** CMake installation and **before**
packaging. An unsigned job artifact is useful for testing. Keep signed and
unsigned packages in different directories.

### Mac

Use a clean universal build, a Developer ID Application identity in your
keychain and an existing notarytool keychain profile. See Apple's
[notarization guide](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution).

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DEPUBLINT_LTO=ON \
  -DEPUBLINT_BUILD_MAC_APP=ON -DCMAKE_INSTALL_LIBDIR=lib \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
cmake --build build-release
ctest --test-dir build-release --output-on-failure
cmake --install build-release --prefix stage
export EPUBLINT_IDENTITY='Developer ID Application: …'
export EPUBLINT_NOTARY_PROFILE='your-keychain-profile'
bash tools/sign_macos.sh stage signed
python3 tools/package_release.py macos-universal --stage stage --output signed
```

The signing script checks the bundle contents and both architectures.
It submits the signed app, CLI and shared library to Apple together. Only
the app can carry a stapled ticket. The script reopens the finished ZIP
and checks its signature, ticket and Gatekeeper assessment. Retain the
Mac wheel and SDK from this same signed build.

### Windows

Use the Windows SDK developer prompt with a trusted code-signing certificate
in the current user's certificate store. Supply the thumbprint and the RFC 3161
timestamp URL from the certificate provider. The [signing script](../tools/sign_windows.ps1)
runs [SignTool](https://learn.microsoft.com/en-us/dotnet/framework/tools/signtool-exe)
on the executable and DLL and checks both signatures before packaging.

```powershell
.\tools\sign_windows.ps1 -Thumbprint $Thumbprint -TimestampUrl $TimestampUrl
python tools/package_release.py windows-x64
```

Repeat with the Arm64 build and `windows-arm64`. Without a trusted certificate,
disclose that the downloads are unsigned. A GitHub build attestation does
not give the executable a Windows publisher signature.

## Browser, Node and VS Code

Follow the [browser build](downloads.md#build-and-test-the-browser-edition)
and run `python3 tools/package_js.py`. It packs only the named files, installs
the Node archive offline, tests the Action and runs the VS Code extension
with its real worker in a test host. Also install the VSIX into an empty profile.

When the engine or Node package changes, review it and run
`python3 tools/package_js.py --update-pin` to record the version and SHA-256
of `epublint-node.tgz` in [the Action pin](../integrations/action/release.json).
The default command verifies the pin on a fresh build of the final commit. Run **Check the published Action**
on the tag after the release goes live.

## Distribution files

Collect the final signed Mac ZIP and both Windows ZIPs with the other
downloads in a folder outside the checkout. From the final commit, run
`python3 tools/make_manifests.py /path/to/downloads`. This adds a Git source
archive and `epublint-packaging.zip`. The latter contains the source formula
for Homebrew, the Mac app cask and a WinGet manifest for both architectures.
Each download has an exact version and hash. The Homebrew formula stages
the pinned dependencies before CMake starts.

Unzip the manifests. Check both Ruby files with `ruby -c` and run
`winget validate --manifest manifests/f/FortunateBooks/EPUBLint/VERSION`
on Windows. Check every URL and hash against the release. Include
`SHA256SUMS.txt` for all assets and verify the public release digests and tag.
This process publishes no packages to external registries.
