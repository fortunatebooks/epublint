"""Each pair changes one feature of an original, otherwise valid publication."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile

from books import book, pack, CHAPTER, STYLE, OPF, NAV


def edit(data, path, old, new):
    assert data[path].count(old) == 1, old
    return {**data, path: data[path].replace(old, new)}


def insert(xml, version=True):
    return edit(book(version), CHAPTER, "</body>", xml + "</body>")


def pairs():
    for version in (2, 3):

        def html(markup):
            return insert(markup, version == 3)

        for tag in ("p", "div", "blockquote", "h2", "pre"):
            for attr in ('colspan="2"', 'rowspan="1"', 'headers="start"', 'href="#start"'):
                content = "<p>Hi</p>" if tag == "blockquote" else "<span>Hi</span>"
                markup = f"<{tag}>{content}</{tag}>"
                yield (
                    f"v{version}-{tag}-{attr.split('=')[0]}",
                    html(markup),
                    html(markup.replace(">", f" {attr}>", 1)),
                )
        row = "<tbody><tr><td>A</td></tr></tbody>"
        caption = "<caption>A</caption>"
        table = html(f"<table>{caption}{row}</table>")
        yield f"v{version}-rowgroup", table, html(row)
        yield f"v{version}-caption", table, html(caption)
        cell = '<table><tr><td colspan="2">A</td></tr></table>'
        yield f"v{version}-cell", html(cell), html(cell.replace("2", "two"))
        if version == 3:
            dl = "<dl><dt>A</dt><dd>B</dd></dl>"
            yield "missing-dt", html(dl), html(dl.replace("<dt>A</dt>", ""))
            yield "missing-dd", html(dl), html(dl.replace("<dd>B</dd>", ""))
        for key in ("1color", "color background"):
            yield (
                f"v{version}-css-{key.split()[0]}",
                book(version == 3),
                edit(book(version == 3), STYLE, "color", key),
            )
    for name, markup, old, new in [
        ("start", '<ol start="-1"><li>A</li></ol>', "-1", "1.5"),
        ("value", '<ol><li value="0">A</li></ol>', "0", "z"),
        ("type", '<ol type="i"><li>A</li></ol>', '"i"', '"ii"'),
        ("reversed", '<ol reversed=""><li>A</li></ol>', '=""', '="false"'),
        ("cols", '<textarea cols="2">x</textarea>', "2", "0"),
        ("rows", '<textarea rows="2">x</textarea>', "2", "-1"),
        ("group", "<dl><div><dt>A</dt><dd>B</dd></div></dl>", "</dl>", "<dt>A</dt><dd>B</dd></dl>"),
        ("picture", "<div/>", "div", "picture"),
        ("column", '<table><colgroup span="1"/><tr><td>A</td></tr></table>', "1", "0"),
    ]:
        yield name, insert(markup), insert(markup.replace(old, new))
    for tag, count in [
        ("mroot", 2),
        ("mfrac", 2),
        ("msup", 2),
        ("msub", 2),
        ("mover", 2),
        ("munder", 2),
        ("msubsup", 3),
        ("munderover", 3),
    ]:
        xml = (
            f'<math xmlns="http://www.w3.org/1998/Math/MathML"><{tag}>'
            + "<mi>x</mi>" * count
            + f"</{tag}></math>"
        )
        good = edit(insert(xml), OPF, 'id="ch"', 'id="ch" properties="mathml"')
        yield tag, good, edit(good, CHAPTER, f"</{tag}>", f"<mi>y</mi></{tag}>")
    svg = (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10"><rect width="5" height="2"/></svg>'
    )
    good = edit(insert(svg), OPF, 'id="ch"', 'id="ch" properties="svg"')
    yield "svg-root", good, edit(good, CHAPTER, svg, '<g xmlns="http://www.w3.org/2000/svg"/>')
    landmark = '<nav epub:type="landmarks"><ol><li><a epub:type="bodymatter" href="text/chapter.xhtml">Start</a></li></ol></nav>'
    good = edit(book(), NAV, "</body>", landmark + "</body>")
    yield "landmark", good, edit(good, NAV, ' epub:type="bodymatter"', "")
    fixed = edit(
        book(), OPF, "</metadata>", '<meta property="rendition:layout">pre-paginated</meta></metadata>'
    )
    meta = '<meta name="viewport" content="width=600,height=800"/>'
    good = edit(fixed, CHAPTER, "</head>", meta + "</head>")
    yield "viewport", good, edit(good, CHAPTER, ",height=800", "")
    for name, valid, invalid in [
        ("layout", "pre-paginated", "fixed"),
        ("orientation", "portrait", "upright"),
        ("spread", "none", "odd"),
    ]:
        override = f"rendition:{name}-"
        spine = edit(good, OPF, 'idref="ch"', f'idref="ch" properties="{override}{valid}"')
        yield "override-" + name, spine, edit(spine, OPF, override + valid, override + invalid)
    left = edit(good, OPF, 'idref="ch"', 'idref="ch" properties="page-spread-left"')
    yield (
        "facing",
        edit(left, OPF, "page-spread-left", "page-spread-left rendition:page-spread-left"),
        edit(left, OPF, "page-spread-left", "page-spread-left rendition:page-spread-center"),
    )
    yield "layout", good, edit(good, OPF, "pre-paginated", "fixed")
    good = edit(book(), OPF, 'id="ch"', 'id="ch" media-overlay="mo"')
    good = edit(
        good,
        OPF,
        "</manifest>",
        '<item id="mo" href="a.smil" media-type="application/smil+xml"/></manifest>',
    )
    good = edit(
        good,
        OPF,
        "</metadata>",
        '<meta property="media:duration">1s</meta><meta property="media:duration" refines="#mo">1s</meta></metadata>',
    )
    path = "EPUB/a.smil"
    par = '<par><text src="text/chapter.xhtml#start"/></par>'
    good[path] = f'<smil xmlns="http://www.w3.org/ns/SMIL" version="3.0"><body>{par}</body></smil>'
    for index, invalid in enumerate(["oops", "01:80", "1:2", "1.", "03:10s"]):
        yield (
            f"duration-{index}",
            good,
            edit(good, OPF, ">1s</meta></metadata>", f">{invalid}</meta></metadata>"),
        )
    yield "par", good, edit(good, path, par, f"<par>{par}</par>")
    yield "seq", good, edit(good, path, par, "<seq/>" + par)


def export(root):
    for name, good, bad in pairs():
        for suffix, data in [("good", good), ("bad", bad)]:
            path = root / f"{name}-{suffix}.epub"
            path.write_bytes(pack(data))
            yield path


if __name__ == "__main__":
    if sys.argv[1] == "--export":
        print(*export(Path(sys.argv[2])), sep="\n")
    else:
        with tempfile.TemporaryDirectory() as tmp:
            paths = list(export(Path(tmp)))
            expected = {"viewport": "HTM_056"}
            for i in range(0, len(paths), 16):
                batch = paths[i : i + 16]
                result = subprocess.run([sys.argv[1], "--json", "-", "--", *batch], capture_output=True)
                lines = result.stdout.splitlines()
                if len(lines) != len(batch) or result.returncode != 1:
                    raise RuntimeError(result.stderr)
                for path, line in zip(batch, lines):
                    name, kind = path.stem.rsplit("-", 1)
                    code = (
                        "CSS-008"
                        if "-css-" in name
                        else "OPF-027"
                        if name.startswith("override-")
                        else expected.get(name, "RSC-005")
                    )
                    errors = [
                        m["ID"]
                        for m in json.loads(line)["messages"]
                        if m["severity"] in ("ERROR", "FATAL")
                    ]
                    if (kind == "good" and errors) or (kind == "bad" and code not in errors):
                        raise AssertionError((name, kind, code, errors))
