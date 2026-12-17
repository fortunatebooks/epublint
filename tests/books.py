"""Small original publications for the test suite. All inputs are synthetic."""
from io import BytesIO
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile

MIME = b"application/epub+zip"
OPF = "EPUB/book.opf"
NAV = "EPUB/nav.xhtml"
CHAPTER = "EPUB/text/chapter.xhtml"
STYLE = "EPUB/style.css"
CONTROL = "META-INF/container.xml"
CONTAINER = """<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
<rootfiles><rootfile full-path="EPUB/book.opf" media-type="application/oebps-package+xml"/></rootfiles>
</container>"""
HTML = 'xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"'
NCX = """<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1">
<head><meta name="dtb:uid" content="example"/></head>
<docTitle><text>One</text></docTitle>
<navMap><navPoint id="p1" playOrder="1"><navLabel><text>Start</text></navLabel>
<content src="text/chapter.xhtml#start"/></navPoint></navMap></ncx>"""


def page(body, head="", v3=True):
    doctype = "<!DOCTYPE html>" if v3 else ""
    return (f'{doctype}<html {HTML} xml:lang="en">\n<head><title>One</title>{head}</head>\n'
            f'<body>{body}</body></html>')


def book(v3=True):
    version = "3.0" if v3 else "2.0"
    modified = '<meta property="dcterms:modified">2024-02-29T23:59:59Z</meta>' if v3 else ""
    nav = ('<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>'
           if v3 else '<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>')
    toc = "" if v3 else ' toc="ncx"'
    package = f"""<package xmlns="http://www.idpf.org/2007/opf" version="{version}" unique-identifier="uid">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
<dc:title>One</dc:title><dc:identifier id="uid">example</dc:identifier>
<dc:language>en</dc:language>{modified}
</metadata>
<manifest>
<item id="ch" href="text/chapter.xhtml" media-type="application/xhtml+xml"/>
<item id="css" href="style.css" media-type="text/css"/>
{nav}
</manifest>
<spine{toc}><itemref idref="ch"/></spine>
</package>"""
    chapter = page('<p id="start">One. 文本. مرحبًا.</p>',
                   '<link rel="stylesheet" type="text/css" href="../style.css"/>', v3)
    data = {"mimetype": MIME, CONTROL: CONTAINER, OPF: package, CHAPTER: chapter,
            STYLE: '/* url(missing.png) */ p { color: #123; }'}
    if v3:
        data[NAV] = page('<nav epub:type="toc"><ol><li><a href="text/chapter.xhtml#start">One</a></li></ol></nav>')
    else:
        data["EPUB/toc.ncx"] = NCX
    return data


def pack(data, *, compress_mime=False, force_zip64=False):
    buffer = BytesIO()
    with ZipFile(buffer, "w", ZIP_DEFLATED) as z:
        for name, value in data.items():
            if name == "mimetype" and not compress_mime:
                z.writestr(name, value, ZIP_STORED)
            elif force_zip64:
                with z.open(name, "w", force_zip64=True) as f:
                    f.write(value if isinstance(value, bytes) else value.encode())
            else:
                z.writestr(name, value)
    return buffer.getvalue()


def changed(data, name, old, new):
    assert old in data[name], (name, old)
    return {**data, name: data[name].replace(old, new, 1)}
