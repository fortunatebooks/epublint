"""Bundle the local WebAssembly worker, notices, UI and an original EPUB into one file."""
import argparse
from base64 import b64encode
from html import escape
from io import BytesIO
from pathlib import Path
import json
import re
import sys
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED, ZIP_STORED

ROOT = Path(__file__).resolve().parents[1]
WEB = ROOT / "web"
sys.path.insert(0, str(ROOT / "tests"))
from books import book, changed, NAV


def example():
    # Fixed timestamps make the packaged example independent of the build date.
    data = changed(book(), NAV, "chapter.xhtml#start", "chapter.xhtml#strat")
    out = BytesIO()
    with ZipFile(out, "w") as epub:
        for name, item in data.items():
            epub.writestr(ZipInfo(name), item, ZIP_STORED if name == "mimetype" else ZIP_DEFLATED)
    return b64encode(out.getvalue()).decode("ascii")


def advice():
    rows = []
    for line in (ROOT / "src/tips.inc").read_text(encoding="utf-8").splitlines():
        if line.startswith("TIP("):
            codes, de, es, fr = json.loads("[" + line[4:-1] + "]")
            rows.append([codes, {"de": de, "es": es, "fr": fr}])
    return json.dumps(rows, ensure_ascii=False, separators=(",", ":"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--module", type=Path, default=ROOT / "build-web/portable")
    parser.add_argument("--output", type=Path, default=ROOT / "out/epublint.html")
    args = parser.parse_args()
    version = re.search(r"project\(epublint VERSION ([0-9.]+) ", (ROOT / "CMakeLists.txt").read_text())
    page = (WEB / "index.html").read_text(encoding="utf-8")
    fields = {
        "VERSION": version.group(1),
        "BOOKS": (WEB / "books.svg").read_text(encoding="utf-8").strip(),
        "STYLE": (WEB / "style.css").read_text(encoding="utf-8"),
        "APP": (WEB / "app.js").read_text(encoding="utf-8").replace("@DEMO@", example()).replace("@TIPS@", advice()),
        "WORKER": (WEB / "worker.js").read_text(encoding="utf-8"),
        "ENGINE": (args.module / "epublint-engine.js").read_text(encoding="utf-8"),
        "NOTICES": escape((args.module / "NOTICES.txt").read_text(encoding="utf-8")),
    }
    for key in ("APP", "WORKER", "ENGINE"):
        if "</script" in fields[key].lower() or "<!--" in fields[key]:
            raise ValueError(f"Cannot embed {key} inside a script element")
    page = re.sub(r"@([A-Z]+)@", lambda m: fields[m[1]], page)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(page.encode("utf-8"))


if __name__ == "__main__":
    main()
