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


def encrypted():
    """An unreadable chapter declared in encryption.xml, with no DRM payload."""
    return {**book(), "META-INF/encryption.xml": (
        '<encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" '
        'xmlns:e="http://www.w3.org/2001/04/xmlenc#"><e:EncryptedData>'
        '<e:EncryptionMethod Algorithm="urn:example"/>'
        f'<e:CipherData><e:CipherReference URI="{CHAPTER}"/></e:CipherData>'
        '</e:EncryptedData></encryption>')}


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


def novel(chapters=100, paragraphs=60):
    """Two related exports. All prose is generated from fixed placeholder words."""
    data = book()
    del data[CHAPTER]
    manifest, spine, nav = [], [], []
    vocabulary = ("sample text alpha beta gamma delta epsilon theta iota kappa lambda "
                  "mu nu xi omicron pi rho sigma tau upsilon phi chi psi omega").split()
    from random import Random
    rng = Random(2026)
    for i in range(1, chapters + 1):
        href = f"text/chapter-{i}.xhtml"
        manifest.append(f'<item id="chapter-{i}" href="{href}" media-type="application/xhtml+xml"/>')
        spine.append(f'<itemref idref="chapter-{i}"/>')
        nav.append(f'<li><a href="{href}#start">Chapter {i}</a></li>')
        body = [f'<h1 id="start">Chapter {i}</h1>']
        for p in range(paragraphs):
            words = " ".join(rng.choices(vocabulary, k=36))
            body.append(f'<p class="prose">{p + 1}. {words}. 文本. مرحبًا.</p>')
        if i < chapters:
            body.append(f'<p><a href="chapter-{i + 1}.xhtml#start">Next</a></p>')
        data["EPUB/" + href] = page("\n".join(body), '<link rel="stylesheet" href="../style.css"/>')
    data[OPF] = data[OPF].replace('<item id="ch" href="text/chapter.xhtml" media-type="application/xhtml+xml"/>',
                                  "\n".join(manifest)).replace('<itemref idref="ch"/>', "\n".join(spine))
    data[NAV] = page('<nav epub:type="toc"><ol>' + "\n".join(nav) + '</ol></nav>')
    data[STYLE] = ".prose {margin:0}\n" + "".join(
        f".sample-{i} {{ color: #123456; margin-top: {i % 10}px; }}\n" for i in range(2048))
    target = f"EPUB/text/chapter-{min(37, chapters)}.xhtml"
    edit = changed(data, target, 'class="prose">1.', 'class="prose">1. Revised.')
    return data, edit
