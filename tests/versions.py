"""Make small EPUB 2 and EPUB 3 examples from the same change to a chapter."""
from pathlib import Path
import argparse

from books import CHAPTER, OPF, book, changed, pack


def examples():
    for v3 in (False, True):
        base = book(v3)
        modern = None if v3 else "RSC-005"
        legacy = "RSC-005" if v3 else None

        def add(markup, before="</p>"):
            return changed(base, CHAPTER, before, markup + before)

        def style(attr):
            return add(f"<style{attr}>p {{color: red}}</style>", "</head>")

        yield v3, "control", base, None
        yield v3, "style-css", style(' type="TEXT/CSS"'), None
        yield v3, "style-no-type", style(""), modern
        yield v3, "style-wrong-type", style(' type="xhtml/css"'), legacy
        param = '<param name="size" value="12"/>'
        yield v3, "object-param", add(f'<object data="../style.css">{param}Text</object>'), legacy
        yield v3, "stray-param", add(param), "RSC-005"
        yield v3, "paragraph-colspan", add('<p colspan="3">One</p>', "</body>"), "RSC-005"
        cell = '<table><tr><td colspan="3">One</td></tr></table>'
        yield v3, "cell-colspan", add(cell, "</body>"), None
        yield v3, "abbr", add('<abbr title="Table of contents">TOC</abbr>'), None
        yield v3, "acronym", add('<acronym title="Portable Network Graphics">PNG</acronym>'), legacy
        yield v3, "section", add('<section><h2>Two</h2></section>', "</body>"), modern
        yield v3, "subject", changed(base, OPF, "</metadata>", "<dc:subject/></metadata>"), legacy


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="New directory for the generated EPUBs")
    args = parser.parse_args()
    args.directory.mkdir(parents=True)
    for v3, name, data, _ in examples():
        path = args.directory / f"{3 if v3 else 2}-{name}.epub"
        path.write_bytes(pack(data))
        print(path.resolve())
