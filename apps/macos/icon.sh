#!/bin/sh
# A source build only needs the vector and Apple's standard tools.
set -eu
out="$2/EPUBLint.iconset"
mkdir -p "$out"
for n in 16 32 128 256 512; do
  for scale in 1 2; do
    suffix=""
    if [ "$scale" = 2 ]; then suffix="@2x"; fi
    side=$((n * scale))
    sips -s format png -z "$side" "$side" "$1" --out "$out/icon_${n}x${n}${suffix}.png" >/dev/null
  done
done
iconutil -c icns "$out" -o "$2/EPUBLint.icns"
