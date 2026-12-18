#!/usr/bin/env bash
# From the repository root in an activated emsdk environment.
set -eu
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release \
  -DEPUBLINT_BUILD_CLI=OFF -DEPUBLINT_BUILD_TESTS=OFF -DEPUBLINT_BUILD_SHARED=OFF \
  -DEPUBLINT_WINDOWED_INFLATE=OFF -DEPUBLINT_BUILD_WEB=ON
cmake --build build-web --target epublint_web --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-1}"
python3 - <<'PY'
import sys
from pathlib import Path
sys.path.insert(0, "tests")
from books import book, changed, encrypted, pack, CHAPTER
dest = Path("build-web")
(dest / "valid.epub").write_bytes(pack(book()))
(dest / "invalid.epub").write_bytes(pack(changed(book(), CHAPTER, '<p id=', '<p colspan="3" id=')))
(dest / "encrypted.epub").write_bytes(pack(encrypted()))
(dest / "truncated.epub").write_bytes(b'PK')
PY
node tests/web.cjs build-web/epublint-engine.js build-web
root=$(em-config EMSCRIPTEN_ROOT)
mkdir -p build-web/portable
cp build-web/epublint-engine.js build-web/portable/
cat LICENSE THIRD_PARTY.md "$root/LICENSE" "$root/system/lib/libc/musl/COPYRIGHT" \
  "$root/system/lib/libcxx/LICENSE.TXT" "$root/system/lib/libcxxabi/LICENSE.TXT" \
  >build-web/portable/NOTICES.txt
