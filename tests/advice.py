"""Every diagnostic has one set of translated tips. JSON stays language-neutral."""
from pathlib import Path
import ctypes
import json
import re
import subprocess
import sys
import tempfile

from books import book, changed, pack, NAV

root = Path(__file__).resolve().parents[1]
source = root / "src"
sys.path.insert(0, str(root / "tools"))
from package_web import advice

lib = ctypes.CDLL(sys.argv[1])
lib.epublint_advice.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
lib.epublint_advice.restype = ctypes.c_char_p
tip = lib.epublint_advice
for code, lang in [(None, b"de"), (b"RSC-012", None), (b"RSC-01", b"fr"),
                   (b"OPF-004a OPF-004b", b"es"), (b"RSC-012", b"he")]:
    assert tip(code, lang) is None

known = set()
for path in source.iterdir():
    if path.suffix in (".hpp", ".cpp"):
        known.update(re.findall(r'"([A-Z][A-Z0-9]{2,5}[-_][0-9]{3}[a-z]?)"', path.read_text(encoding="utf-8")))
# Some EPUBCheck codes retain a legacy underscore separator.
assert {"RSC-012", "HTM_056", "MED_010"}.issubset(known)
seen = set()
for group, translations in json.loads(advice()):
    for code in group.split():
        assert code not in seen, code
        for language, text in translations.items():
            assert text and tip(code.encode(), language.encode()).decode() == text
        seen.add(code)
assert seen == known, (known - seen, seen - known)

with tempfile.TemporaryDirectory() as folder:
    path = Path(folder) / "example.epub"
    path.write_bytes(pack(changed(book(), NAV, "#start", "#strat")))
    cli = sys.argv[2]

    def run(*args, status=1):
        output = subprocess.run([cli, *args, path], capture_output=True)
        assert output.returncode == status, output.stderr
        return output.stdout

    baseline = run("--json", "-")
    for lang in ("de", "es", "fr"):
        assert tip(b"RSC-012", lang.encode()) in run("--language", lang)
        assert run("--language", lang, "--json", "-") == baseline
    run("--language", "fr", "--language", "es", status=2)
    run("--language", "unknown", status=2)
