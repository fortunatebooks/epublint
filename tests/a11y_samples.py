"""Original cases with just one intended accessibility change at a time."""
from books import CHAPTER, NAV, OPF, STYLE, book, changed, page
from base64 import b64decode

PROPERTIES = {
    "accessMode": "textual", "accessibilityFeature": "structuralNavigation",
    "accessibilityHazard": "none", "accessModeSufficient": "textual",
    "accessibilitySummary": "Short text with section headings and navigation."
}


def sample(body="<h1>One</h1><p>Two.</p>", *, omit="", v3=True):
    data = book(v3)
    if v3:
        data = changed(data, OPF, '<package ', '<package xml:lang="en" ')
        meta = "".join(f'<meta property="schema:{k}">{v}</meta>\n' for k, v in PROPERTIES.items() if k != omit)
        data[NAV] = page('<nav epub:type="toc" role="doc-toc"><h1>Contents</h1>'
                         '<ol><li><a href="text/chapter.xhtml#start">One</a></li></ol></nav>'
                         '<nav epub:type="landmarks" hidden=""><h2>Landmarks</h2><ol><li>'
                         '<a epub:type="bodymatter" href="text/chapter.xhtml#start">Begin</a></li></ol></nav>')
        data[NAV] = data[NAV].replace('xml:lang="en"', 'lang="en" xml:lang="en"')
    else:
        meta = "".join(f'<meta name="schema:{k}" content="{v}"/>\n' for k, v in PROPERTIES.items() if k != omit)
    data = changed(data, OPF, '</metadata>', meta + '</metadata>')
    if "<img " in body:
        # Single pixel used only to exercise the markup.
        data["EPUB/dot.png"] = b64decode(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=")
        data = changed(data, OPF, '</manifest>', '<item id="dot" href="dot.png" media-type="image/png"/></manifest>')
    data[CHAPTER] = page('<div id="start">' + body + '</div>',
                         '<link rel="stylesheet" type="text/css" href="../style.css"/>', v3)
    if v3:
        data[CHAPTER] = data[CHAPTER].replace('xml:lang="en"', 'lang="en" xml:lang="en"')
    return data


def comparisons():
    return {
        "base": sample(),
        "no-alt": sample('<h1>One</h1><img src="../dot.png"/>'),
        "decorative": sample('<h1>One</h1><img src="../dot.png" alt=""/>'),
        "described": sample('<h1>One</h1><img src="../dot.png" alt="A black dot"/>'),
        "metadata-language": changed(sample(), OPF, ' xml:lang="en"', ''),
        "language": changed(sample(), CHAPTER, 'lang="en" xml:lang="en"', ''),
        "empty-heading": sample('<h1>One</h1><h2></h2>'),
        "skipped-level": sample('<h1>One</h1><h3>Three</h3>'),
        "no-header": sample('<h1>One</h1><table><tr><td>Year</td><td>2020</td></tr></table>'),
        "broken-aria": sample('<h1>One</h1><p aria-labelledby="gone">Two.</p>'),
        "no-hazard": sample(omit="accessibilityHazard"),
        "low-contrast": {**sample(), STYLE: 'body {background: #fff;} p {color: #eee;}'},
    }
