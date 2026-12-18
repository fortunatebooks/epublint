"""Run the AppKit check against original fixtures, without opening a user's book."""
from pathlib import Path
import os
import subprocess
import sys
from tempfile import TemporaryDirectory

from books import CHAPTER, NAV, book, changed, encrypted, novel, pack, page
from a11y_samples import sample

with TemporaryDirectory() as folder:
    root = Path(folder)
    (root / "Unpacked.epub").mkdir()
    (root / "A Small Book.epub").write_bytes(pack(book()))
    (root / "The Paper Lantern.epub").write_bytes(pack(changed(book(), NAV, "#start", "#strat")))
    (root / "Access.epub").write_bytes(pack(sample('<h1>One</h1><img src="../dot.png"/>')))
    (root / "Encrypted.epub").write_bytes(pack(encrypted()))
    (root / "Damaged.epub").write_bytes(b"incomplete")
    (root / "A Small Book.txt").write_text("plain text")
    problems = '<a href="nowhere.xhtml">Go</a>' * 1100
    chapter = page('<p id="start">' + problems + '</p>')
    (root / "Repeated.epub").write_bytes(pack({**book(), CHAPTER: chapter}))
    if os.getenv("EPUBLINT_MAC_BENCH"):
        (root / "Novel.epub").write_bytes(pack(novel()[0]))
    subprocess.run([sys.argv[1], root, sys.argv[2]], timeout=45, check=True)
