#!/bin/bash
# Sign a clean, local CMake install. Run package_release.py on this same
# staging directory afterwards so the SDK and wheel use the signed library.
set -euo pipefail
set +x
: "${EPUBLINT_IDENTITY:?Select a Developer ID Application identity}"
stage=${1:-stage}
output=${2:-out}
cli="$stage/bin/epublint"
app="$stage/EPUBLint.app"
version=$("$cli" --version)
[[ "$version" =~ ^EPUBLint\ [0-9]+\.[0-9]+\.[0-9]+$ ]]
lib="$stage/lib/libepublint.${version#EPUBLint }.dylib"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$output" "$work/upload"
zip="$output/epublint-macos-app.zip"
if [[ -f "$zip" ]]; then
    echo "Use an empty output folder for the signed app." >&2
    exit 1
fi
# Refuse accidental local files or symlinks inside the bundle.
python3 - "$app" "$cli" "$lib" <<'PY'
from pathlib import Path
import sys
app, cli, lib = map(Path, sys.argv[1:])
allowed = {"Contents", "Contents/Info.plist", "Contents/MacOS", "Contents/MacOS/EPUBLint",
           "Contents/Resources", "Contents/Resources/LICENSE", "Contents/Resources/THIRD_PARTY.md",
           "Contents/Resources/EPUBLint.icns", "Contents/Resources/books.svg"}
if (any(p.is_symlink() for p in [app, cli, lib, *app.rglob("*")])
        or {str(p.relative_to(app)) for p in app.rglob("*")} != allowed):
    raise SystemExit("Sign only a fresh install of the app, command line tool and library.")
PY
for path in "$app/Contents/MacOS/EPUBLint" "$cli" "$lib"; do
    lipo "$path" -verify_arch arm64 x86_64
done
xattr -cr "$app" "$cli" "$lib"
for path in "$app" "$cli" "$lib"; do
    codesign --force --timestamp --options runtime --sign "$EPUBLINT_IDENTITY" "$path"
    codesign --verify --strict --all-architectures "$path"
    ditto --norsrc --noextattr "$path" "$work/upload/$(basename "$path")"
done
ditto -c -k --norsrc --noextattr "$work/upload" "$work/submission.zip"
if [[ -n "${EPUBLINT_NOTARY_PROFILE:-}" ]]; then
    auth=(--keychain-profile "$EPUBLINT_NOTARY_PROFILE")
else
    auth=(--key "${APPLE_API_KEY_PATH:?Missing key file}" --key-id "${APPLE_API_KEY:?Missing key ID}"
          --issuer "${APPLE_API_ISSUER:?Missing issuer}")
fi
xcrun notarytool submit "$work/submission.zip" "${auth[@]}" --wait --output-format json > "$work/ticket.json"
python3 - "$work/ticket.json" <<'PY'
import json, sys
with open(sys.argv[1]) as f:
    ticket = json.load(f)
if ticket.get("status") != "Accepted":
    raise SystemExit("Notarization did not succeed. Inspect notarytool history and log.")
print("Notarization accepted.")
PY
xcrun stapler staple "$app"
ditto -c -k --norsrc --noextattr --keepParent "$app" "$zip"
ditto -x -k "$zip" "$work/check"
result="$work/check/EPUBLint.app"
codesign --verify --deep --strict --all-architectures "$result"
xcrun stapler validate "$result"
spctl --assess --type execute "$result"
