#include "book.hpp"
#include "accessibility.hpp"
#include "attributes.hpp"
#include "semantics.hpp"

namespace lint {
namespace {
using rules::Tag;
using enum Tag;

enum class Terms : unsigned char { empty, terms, descriptions, groups };

struct Frame {
    Terms terms = Terms::empty;
    unsigned char operands = 0;
    bool term_group = false;
    Tag tag = Other;
    u32 flags = 0, ancestors = 0, children = 0;
    Role links = Role::link;
    bool text = false, label = false, list = false, fallback = false, dictionary_entry = false;
    bool dictionary = false, in_dictionary = false, has_entry = false, condensed = false;
    bool direct_text = false;
    u32 reference = missing, group = 0, table = 0;
};

bool has_text(View s) {
    return std::any_of(s.begin(), s.end(), [](char c) { return !space(c); });
}

bool positive_length(View value) {
    if (value.empty()) return false;
    bool nonzero = false, dot = false;
    for (char c : value) {
        if (c == '.' && !dot) {
            dot = true;
            continue;
        }
        if (!digit(c)) return false;
        nonzero |= c != '0';
    }
    return nonzero;
}

struct DocumentReader final : Visitor {
    Summary& doc;
    std::unique_ptr<Accessibility> audit;
    const bool navigation, data_navigation;
    bool wrong_root = false;
    std::array<Frame, 257> frames;
    u32 sequence = 0, heads = 0, bodies = 0, titles = 0, maps = 0, points = 0, styles = 0, keys = 0;
    bool play_order_seen = false;
    Set landmarks, prefixes;
    std::string time_text;
    size_t time_depth = 0;
    // These references resolve within a single document and die with the reader.
    // While parsing, each ID indexes its own first location for duplicate diagnostics.
    // An SVG element may have both id and xml:id. Give them one reading position
    // when parsing ends. References to unordered_map entries survive a rehash.
    std::vector<Pos> first_ids;
    std::vector<std::pair<u32*, u32>> aliases;
    std::vector<std::pair<std::string, Pos>> local_targets;

    struct HeaderTarget {
        std::string id;
        Pos where;
        u32 table;
    };

    lint::Map<u32> table_headers;
    std::vector<HeaderTarget> header_targets;
    Pos style_at;
    std::string style;

    DocumentReader(const Item& item, bool epub3, Summary& result)
        : Visitor({result, item.path}, item.type, epub3), doc(result),
          navigation((item.properties & Property::Nav) != 0),
          data_navigation((item.properties & DataNav) != 0) {
        if (doc.accessibility) audit = std::make_unique<Accessibility>(*this);
    }

    void id(View key, u32 element_order) {
        if (key.empty() || std::any_of(key.begin(), key.end(), space) ||
            ((!v3 || media != xhtml) && !ncname(key)))
            syntax("Invalid identifier " + quote(key) + ".");
        doc.cost.charge(key.size());
        auto [entry, added] = doc.ids.emplace(key, u32(first_ids.size() + 1));
        if (added) {
            first_ids.push_back(pos());
            if (entry->second != element_order) aliases.emplace_back(&entry->second, element_order);
        } else {
            auto& first = first_ids[entry->second - 1];
            if (first.line) {
                err("RSC-005", "ID " + quote(key) + " is also used later in this file.", first);
                first = {}; // Report the first occurrence only once.
            }
            syntax("Duplicate ID " + quote(key) + ".");
        }
    }

    void ref(View url, Role role, View type = {}, bool fallback = false) {
        if (!url.data()) return;
        if (trim(url).empty() && role != Role::link) syntax("Empty resource reference.");
        doc.ref(url, pos(), role, type, fallback);
    }

    void srcset(View candidates, Role role, View type = {}) {
        while (!(candidates = trim(candidates)).empty()) {
            if (candidates.size() >= 5 && ieq(candidates.substr(0, 5), "data:")) {
                auto comma = candidates.find(',');
                if (comma == View::npos) {
                    syntax("Invalid data URL.");
                    return;
                }
                ref(candidates.substr(0, comma), role, type);
                auto next = candidates.find(',', comma + 1);
                if (next == View::npos) return;
                candidates.remove_prefix(next + 1);
                continue;
            }
            auto end = candidates.find_first_of(" \t\r\n");
            auto url = candidates.substr(0, end);
            candidates.remove_prefix(url.size());
            bool comma = url.ends_with(',');
            while (url.ends_with(',')) url.remove_suffix(1);
            if (!url.empty()) ref(url, role, type);
            if (!comma) {
                auto sep = candidates.find(',');
                if (sep == View::npos) break;
                candidates.remove_prefix(sep + 1);
            }
        }
    }

    void start_style() {
        if (styles) {
            syntax("Nested style element.");
            return;
        }
        styles = u32(depth);
        style.clear();
        style_at = pos();
    }

    void aria(View key, View value) {
        if (!rules::aria.contains(key)) {
            syntax("Unknown ARIA attribute aria-" + std::string(key.substr(0, 96)) + ".");
        } else if (rules::aria_ids.contains(key)) {
            if (trim(value).empty()) syntax("An ARIA target ID is required.");
            if (log.accessibility && one_of(key, "activedescendant", "details", "errormessage") &&
                trim(value).find_first_of(" \r\n\t\f") != View::npos)
                err("A11Y-019", "This ARIA attribute must identify just one element.", pos());
            words(value, [&](View target) {
                doc.cost.charge(target.size());
                local_targets.emplace_back(target, pos());
            });
        } else if (rules::aria_boolean.contains(key) && !one_of(value, "true", "false")) {
            syntax("Expected true or false for aria-" + std::string(key) + ".");
        } else if (key == "live" && !one_of(value, "off", "polite", "assertive")) {
            syntax("Invalid aria-live value.");
        } else if (key == "level" && (value.empty() || !std::all_of(value.begin(), value.end(), digit) ||
                                      value.find_first_not_of('0') == View::npos))
            syntax("Expected a positive aria-level.");
    }

    void attributes(Attrs a, Frame& f, const rules::Rule& rule = {}) {
        View lang, xml_lang;
        const u32 element_order = u32(first_ids.size() + 1);
        if (depth == 1 && v3) {
            if (auto declarations = a.get("prefix", ns_epub); declarations.data())
                declare_prefixes(*this, pos(), declarations, prefixes);
        }
        for (auto pair = a.data; *pair; pair += 2) {
            QName key(*pair);
            auto k = key.local;
            View v = pair[1];
            if ((f.flags & rules::Known) && key.uri.empty()) {
                if (!rules::html_attribute(rule, k, v3))
                    syntax("Unexpected XHTML attribute " + quote(k) + " on " + quote(rule.name) + ".");
                else if (v3 && k.starts_with("aria-"))
                    aria(k.substr(5), v);
                else if (v3 && k == "role" && !rules::roles.contains(v))
                    syntax("Unknown ARIA role " + quote(v) + ".");
                else if (k == "dir" && !one_of(v, "ltr", "rtl") && (!v3 || v != "auto"))
                    syntax("Invalid text direction.");
            }
            if ((f.flags & rules::Known) && key.uri == ns_xml && !one_of(k, "lang", "space", "base"))
                syntax("Unexpected XML attribute " + quote(k) + " on an XHTML element.");
            if (key.uri == ns_epub && v3) {
                if (k == "prefix" && depth != 1)
                    syntax("Declare epub:prefix on the document root.");
                else if (!one_of(k, "type", "prefix", "textref", "refines"))
                    syntax("Unknown EPUB attribute " + quote(k) + ".");
            } else if ((f.flags & rules::Known) && !key.uri.empty() &&
                       !one_of(key.uri, ns_xml, ns_epub, ns_xlink, "http://www.w3.org/2001/10/synthesis",
                               "http://www.w3.org/2005/11/its", "http://www.w3.org/2001/xml-events",
                               "http://www.w3.org/1999/xhtml/vocab#",
                               "http://www.w3.org/2001/XMLSchema-instance")) {
                if (!v3)
                    syntax("Custom attributes are not allowed in EPUB 2 XHTML.");
                else if (reserved_namespace(key.uri))
                    err("HTM_054", "This custom attribute uses a reserved namespace domain.", pos());
            }
            if (k == "id" && (key.uri.empty() || key.uri == ns_xml))
                id(v, element_order);
            else if (!v3 && key.uri.empty() && one_of(k, "link", "vlink", "alink", "bgcolor", "text"))
                syntax("Obsolete presentational attribute " + quote(k) + ".");
            else if (k == "lang") {
                if (key.uri == ns_xml)
                    xml_lang = v;
                else if (key.uri.empty())
                    lang = v;
            } else if (k == "style" && key.uri.empty())
                check_css(doc, path, v, pos(), true);
            else if (k == "base" && key.uri == ns_xml && depth == 1)
                doc.save(doc.base, v);
            else if (k == "type" && key.uri == ns_epub) {
                if (!v3) syntax("epub:type is an EPUB 3 attribute.");
                if (trim(v).empty()) syntax("Expected a nonempty semantic term in epub:type.");
                words(v, [&](View term) {
                    if (term == "pagebreak")
                        doc.page_break = true;
                    else if (term == "dictionary") {
                        if (f.tag == Body || f.tag == Section)
                            doc.dictionary = f.dictionary = true;
                        else
                            syntax("Use dictionary on a body or section element.");
                    } else if (term == "index")
                        doc.index = true;
                    else if (term == "index-entry-list" || term == "index-entry")
                        doc.index_entries = true;
                    else if (term == "region-based" && f.tag != Nav)
                        err("HTM-052", "Region-based navigation requires a nav element.", pos());
                    else if (term.find(':') != View::npos)
                        check_semantic_prefix(*this, pos(), term, prefixes);
                });
                if (f.tag == Title) syntax("epub:type is not allowed on title.");
            } else if (key.uri.empty() && k == "itemscope")
                doc.microdata = true;
            else if (key.uri.empty() && k == "typeof")
                doc.rdfa = true;
            else if (key.uri.empty() && k.starts_with("on") && k.size() > 2)
                doc.features |= Property::Script;
            else if (key.uri.empty() && k.starts_with("data-") &&
                     (k.size() == 5 ||
                      std::any_of(k.begin(), k.end(), [](char ch) { return ch >= 'A' && ch <= 'Z'; })))
                err("HTM-061", "Invalid custom data attribute.", pos());
            else if (v3 && k == "role" && v == "doc-endnote")
                warn("RSC-017", "The doc-endnote role is deprecated.", pos());
            else if (k == "ph" && key.uri == "http://www.w3.org/2001/10/synthesis" && trim(v).empty())
                warn("HTM-007", "Pronunciation must not be empty.", pos());
        }
        if (v3 && one_of(a.get("role"), "doc-pageheader", "doc-pagefooter") &&
            (f.tag == Section || a.contains("aria-label") || a.contains("aria-labelledby")))
            syntax("Page headers and footers cannot name a section or carry an accessible name.");
        if (v3 && a.contains("itemprop") &&
            ((f.tag == A && !a.contains("href")) || (f.tag == Iframe && !a.contains("src"))))
            syntax("Microdata requires a resource URL here.");
        if (v3 && f.tag == Table && a.contains("border") && !one_of(a.get("border"), "", "1"))
            syntax("The table border attribute must be empty or 1.");
        if (v3 && f.tag == Body && a.contains("role") &&
            !one_of(a.get("role"), "application", "document", "none", "presentation"))
            syntax("Invalid ARIA role on body.");
        if (v3 && (f.tag == Ol || f.tag == Ul) && a.get("role") == "directory")
            syntax("Obsolete directory role on list.");
        if (v3 && navigation && f.tag == Nav && (a.contains("aria-label") || a.contains("aria-labelledby")))
            syntax("Use a heading to label the navigation section.");
        if (lang.data() && xml_lang.data() && !ieq(lang, xml_lang)) syntax("lang and xml:lang must agree.");
        if ((!lang.empty() && !language(lang)) || (!xml_lang.empty() && !language(xml_lang)))
            syntax("Malformed language tag.");
    }

    void structure(Frame& parent, Frame& f, QName n) {
        auto tag = f.tag;
        auto p = parent.tag;
        if ((f.flags & rules::Legacy && v3) || (f.flags & rules::Modern && !v3) || !f.flags)
            syntax("Unexpected XHTML element " + quote(n.local) + ".");
        if (p == Html) {
            if (tag == Head) {
                if (++heads > 1 || bodies) syntax("The head must precede the body.");
            } else if (tag == Body) {
                if (++bodies > 1 || !heads) syntax("Expected one body after the head.");
            } else
                syntax("Only head and body are allowed inside html.");
        } else if (p == Head) {
            if (tag == Title && ++titles > 1) syntax("Duplicate title.");
            if (tag != Title && tag != Meta && tag != Link && tag != Base && tag != Script &&
                tag != Style && !one_of(n.local, "noscript", "template"))
                syntax("Unexpected child of head.");
        } else if (p != ForeignObject && p != SvgTitle && p != Svg &&
                   (tag == Head || tag == Body || (tag == Html && depth != 1) || tag == Title))
            syntax("Misplaced document structure element.");
        if (p == ForeignObject) {
            if (tag == Html || tag == Head || tag == Title || tag == Base)
                syntax("An SVG foreignObject contains XHTML flow content or a single body.");
            if (parent.label || (tag == Body && parent.children != 1))
                syntax("An XHTML body must be the only child of foreignObject.");
            if (tag == Body) parent.label = true;
        }
        // Transparent elements such as links inherit a phrasing-only context.
        if (tag == A && (parent.flags & rules::PhrasingOnly || !v3)) f.flags |= rules::PhrasingOnly;
        if (tag == Style && p != Head && p != Foreign) syntax("Place XHTML style elements in the head.");
        if (!v3 && n.local == "param" && p != Object) syntax("A param must be inside an object.");
        if (tag == Base && p != Head) syntax("The base element belongs in the head.");
        if (p == Title || p == Script || p == Style) syntax("Only text is allowed in this element.");
        if (tag == DetailsSummary && (p != Details || parent.children != 1))
            syntax("Summary must be the first child of details.");
        if (p == Details && parent.children == 1 && tag != DetailsSummary)
            syntax("Expected summary at the start of details.");
        if (tag == Caption && (p != Figure || (parent.children > 1 && parent.label)))
            syntax("The figcaption element belongs at the start or end of a figure.");
        if (p == Figure) {
            if (parent.list || (tag == Caption && parent.label)) syntax("Misplaced figure caption.");
            if (tag == Caption) {
                parent.list = parent.children > 1;
                parent.label = true;
            }
        }
        if ((p == Dl || parent.term_group) && tag != Script && n.local != "template") {
            if (!v3) {
                if (tag != Dt && tag != Dd) syntax("Expected a term or description.");
            } else if (p == Dl && tag == Div &&
                       (parent.terms == Terms::empty || parent.terms == Terms::groups)) {
                parent.terms = Terms::groups;
                f.term_group = true;
            } else if (tag == Dt && parent.terms != Terms::groups) {
                if (parent.term_group && parent.terms == Terms::descriptions)
                    syntax("A div in dl can only wrap one term group.");
                parent.terms = Terms::terms;
            } else if (tag == Dd && (parent.terms == Terms::terms || parent.terms == Terms::descriptions)) {
                parent.terms = Terms::descriptions;
            } else
                syntax("Expected terms followed by descriptions. Use div wrappers consistently.");
        } else if (tag == Dt || tag == Dd)
            syntax("Term or description outside a definition list.");
        if (p == Picture && tag != Script && n.local != "template") {
            if (parent.label || (tag != Img && tag != Source))
                syntax("Expected sources followed by one image.");
            if (tag == Img) parent.label = true;
        }
        if ((tag == Rows || one_of(n.local, "caption", "colgroup")) && p != Table)
            syntax("Table sections and captions must be direct children of table.");
        if ((parent.flags & rules::Empty) ||
            ((parent.flags & rules::PhrasingOnly) && (f.flags & rules::Block)))
            syntax("Element " + quote(n.local) + " is not allowed inside this parent.");
        if ((p == Ul || p == Ol) && tag != Li && tag != Script && n.local != "template")
            syntax("A list must contain list items.");
        if (tag == Li && p != Ol && p != Ul && p != Menu) syntax("List item outside a list.");
        if (p == Tr && tag != Cell && tag != Script) syntax("Expected a table cell.");
        if (p == Rows && tag != Tr && tag != Script) syntax("Expected a table row.");
        if (tag == Cell && p != Tr) syntax("Cell outside a table row.");
        if (tag == Tr && p != Table && p != Rows) syntax("Row outside a table.");
        if (p == Table && tag != Tr && tag != Rows &&
            !one_of(n.local, "caption", "colgroup", "col", "script", "template"))
            syntax("Unexpected child of table.");
        if ((f.ancestors & rules::Anchor) && (tag == A || (f.flags & rules::Interactive && tag != Label)))
            syntax("An anchor cannot contain another interactive element.");
        if ((f.ancestors & rules::Dfn) && (f.flags & rules::Dfn)) syntax("Nested definition.");
        if ((f.ancestors & rules::Button) && (f.flags & rules::Interactive))
            syntax("Interactive descendant of button.");
        if ((f.ancestors & rules::Form) && tag == Form) syntax("Nested form.");
        if (!v3 && (p == Body || p == Blockquote) && !(f.flags & rules::Block) &&
            !one_of(n.local, "script", "del", "ins"))
            syntax("EPUB 2 requires a block-level child here.");
    }

    // Test the expanded name before dispatching to the HTML, SVG or MathML
    // reader. Only XHTML links and list items count in a region map.
    void region_child(Frame& parent, QName child) {
        if (parent.tag == Nav && child.is(ns_html, "ol"))
            parent.list = true;
        else if (parent.tag == Ol && !child.is(ns_html, "li"))
            syntax("A region list may only contain list items.");
        else if (parent.tag == Li) {
            if (parent.children == 1)
                parent.label = child.is(ns_html, "a") || child.is(ns_html, "span");
            else if (parent.children > 2 || !child.is(ns_html, "ol"))
                syntax("A region link may only be followed by one ordered list.");
        } else if (parent.tag == Span && frames[depth - 2].tag == Li && !child.is(ns_html, "a"))
            syntax("A paired region can contain only links.");
    }

    void navigation_structure(Frame& parent, Frame& f, Attrs a) {
        if (f.tag == Nav) {
            auto types = a.get("type", ns_epub);
            if (types.empty()) doc.untyped_nav = true;
            if (has(types, "region-based")) {
                f.links = Role::region;
                doc.region = true;
            } else if (has(types, "toc")) {
                ++doc.toc;
                f.links = Role::nav;
            } else if (has(types, "page-list")) {
                ++doc.page_lists;
                f.links = Role::page;
            } else if (has(types, "landmarks")) {
                ++doc.landmarks;
                f.links = Role::landmark;
            } else if (navigation && types.empty())
                syntax("Navigation sections need an epub:type.");
        }
        if (f.links == Role::region) return;
        if (!navigation || f.links == Role::link) return;
        if (parent.tag == Nav) {
            if (f.tag == Ol) {
                if (parent.list) syntax("Repeated navigation list.");
                parent.list = true;
            } else if (!(f.flags & rules::Heading) || parent.children != 1)
                syntax("A navigation section accepts a heading and an ordered list.");
        } else if (parent.tag == Li) {
            if (parent.children == 1 && (f.tag == Span || f.tag == A))
                parent.label = true;
            else if (parent.children == 2 && f.tag == Ol)
                parent.list = true;
            else
                syntax("Expected a navigation label followed by an optional nested list.");
            if (f.tag == Span) parent.fallback = true;
        }
    }

    void cell_headers(QName n, Attrs a, u32 table) {
        // A later th can supply the requested ID. Resolve it after this document
        // and require the same nearest table, even for nested tables.
        auto cell = a.get("id");
        if (n.local == "th" && !cell.empty()) {
            doc.cost.charge(cell.size());
            table_headers.emplace(cell, table);
        }
        auto names = a.get("headers");
        if (!names.data()) return;
        std::unordered_set<View> seen;
        words(names, [&](View idref) {
            if (idref == cell)
                syntax("A table cell cannot reference itself in headers.");
            else if (!seen.insert(idref).second)
                syntax("Duplicate table header ID " + quote(idref) + ".");
            else {
                doc.cost.charge(idref.size());
                header_targets.push_back({std::string(idref), pos(), table});
            }
        });
    }

    void html_element(QName n, Attrs a, Frame& parent, Frame& f) {
        auto rule = rules::html.get(n.local);
        f.tag = rule.tag;
        f.flags = rule.flags;
        if (v3 && !f.flags && custom_element(n.local)) {
            f.tag = Custom;
            f.flags = rules::Known;
        }
        if (f.tag == Form) f.flags |= rules::Form;
        structure(parent, f, n);
        rule.tag = f.tag;
        attributes(a, f, rule);
        navigation_structure(parent, f, a);
        if (v3) {
            auto integer = [&](View key, bool positive) {
                auto value = a.get(key);
                if (!value.data()) return;
                if (!positive && value.starts_with('-')) value.remove_prefix(1);
                if (value.empty() || value.find_first_not_of("0123456789") != View::npos ||
                    (positive && value.find_first_not_of('0') == View::npos))
                    syntax("Invalid integer for " + quote(key) + ".");
            };
            if (f.tag == Ol) {
                integer("start", false);
                if (a.contains("type") && !one_of(a.get("type"), "1", "a", "A", "i", "I"))
                    syntax("Invalid ordered list marker type.");
                if (auto value = a.get("reversed"); !value.empty() && !ieq(value, "reversed"))
                    syntax("Expected an empty value or reversed.");
            } else if (f.tag == Li) {
                integer("value", false);
                if (parent.tag != Ol && a.contains("value"))
                    syntax("List item values require an ordered list.");
            } else if (n.local == "textarea") {
                integer("cols", true);
                integer("rows", true);
            } else if (one_of(n.local, "col", "colgroup"))
                integer("span", true);
        }
        switch (f.tag) {
        case A:
        case Area: {
            auto href = a.get("href");
            if (data_navigation && f.links == Role::region && !href.data())
                syntax("A region link needs an href.");
            if (href.data()) {
                if (f.links == Role::landmark) {
                    auto kind = a.get("type", ns_epub);
                    if (parent.tag == Li && trim(kind).empty()) syntax("A landmark link needs epub:type.");
                    if (!kind.empty() &&
                        !landmarks.insert(std::string(kind) + "\n" + std::string(href)).second)
                        syntax("A landmark with this type and destination already exists.");
                }
                if (href.size() >= 11 && ieq(href.substr(0, 11), "javascript:"))
                    doc.features |= Property::Script;
                else
                    ref(href, f.links);
            }
            break;
        }
        case Img:
            if (v3 && a.contains("border") && a.get("border") != "0")
                syntax("The obsolete image border attribute only accepts 0.");
            if (!v3 && !a.contains("alt")) syntax("An img needs alt text. Use alt=\"\" for decoration.");
            if (!a.contains("src") && !a.contains("srcset")) syntax("Missing image source.");
            ref(a.get("src"), parent.tag == Picture ? Role::picture_image : Role::image);
            srcset(a.get("srcset"), parent.tag == Picture ? Role::picture_image : Role::image);
            f.text = !a.get("alt").empty();
            break;
        case Table:
            f.table = sequence;
            break;
        case Cell:
            if (v3) cell_headers(n, a, f.table);
            for (View key : {"colspan"sv, "rowspan"sv}) {
                auto value = a.get(key);
                if (!value.data()) continue;
                unsigned span = 0;
                auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), span);
                bool outside = v3 && (key == "colspan" ? span == 0 || span > 1000 : span > 65534);
                if (ec != std::errc{} || end != value.data() + value.size() || outside)
                    syntax("Invalid table cell " + quote(key) + ".");
            }
            if (a.contains("scope") && !one_of(a.get("scope"), "row", "col", "rowgroup", "colgroup"))
                syntax("Invalid table header scope.");
            break;
        case Picture:
            break;
        case Link: {
            auto rel = a.get("rel");
            bool sheet = false, alternate = false;
            words(rel, [&](View keyword) {
                sheet |= ieq(keyword, "stylesheet");
                alternate |= ieq(keyword, "alternate");
            });
            if (alternate && sheet && a.get("title").empty())
                err("CSS-015", "Give alternate stylesheets a title.", pos());
            if (sheet)
                ref(required(a, "href"), Role::sheet, a.get("type"));
            else if (a.contains("href"))
                ref(a.get("href"), Role::metadata, a.get("type"));
            else if (!a.contains("resource") && !a.contains("about"))
                syntax("Expected a link destination.");
            break;
        }
        case Base:
            if (a.contains("href")) {
                if (!doc.base.empty())
                    syntax("Only one base URL is allowed.");
                else {
                    doc.save(doc.base, a.get("href"));
                    doc.base_from = doc.refs.size();
                }
            }
            break;
        case Meta:
            if (ieq(a.get("name"), "viewport") && !doc.viewports++) {
                doc.save(doc.viewport, a.get("content"));
                doc.viewport_pos = pos();
            }
            break;
        case Time:
            if (a.contains("datetime")) {
                if (!html_datetime(a.get("datetime"))) syntax("Invalid datetime on time element.");
            } else if (!time_depth) {
                time_depth = depth;
                time_text.clear();
            }
            break;
        case Script: {
            if (v3 && a.contains("charset") && (!a.contains("src") || !ieq(a.get("charset"), "utf-8")))
                syntax("The obsolete script charset attribute requires an external UTF-8 script.");
            auto type = trim(a.get("type"));
            if (type.empty() || javascript(type))
                doc.features |= Property::Script;
            else if (type != "module" && a.contains("src"))
                syntax("Data blocks cannot have a script src attribute.");
            ref(a.get("src"), Role::script, type);
            break;
        }
        case Style:
            if (v3 && a.contains("type") && !ieq(a.get("type"), "text/css"))
                syntax("Omit type on style, or use text/css.");
            if (!v3 && trim(a.get("type")).empty()) syntax("EPUB 2 style elements need a type.");
            start_style();
            break;
        case Audio:
        case Video:
            f.group = sequence;
            ref(a.get("src"), f.tag == Video ? Role::video : Role::media, a.get("type"));
            ref(a.get("poster"), Role::poster);
            break;
        case Source:
            if (parent.tag == Picture && (!a.contains("srcset") || a.contains("src")))
                syntax("Use srcset instead of src for picture sources.");
            if ((parent.tag == Video || parent.tag == Audio) &&
                (!a.contains("src") || a.contains("srcset")))
                syntax("A media source requires src and cannot use srcset.");
            ref(a.get("src"), parent.tag == Video ? Role::video_source : Role::audio_source, a.get("type"));
            if (a.contains("src") && !doc.refs.empty()) doc.refs.back().group = parent.group;
            srcset(a.get("srcset"), Role::picture_source, a.get("type"));
            if (parent.tag != Picture && parent.tag != Audio && parent.tag != Video)
                syntax("Unexpected source element.");
            break;
        case Object:
            if (a.contains("data")) {
                f.reference = u32(doc.refs.size());
                ref(a.get("data"), Role::object, a.get("type"));
            } else if (v3)
                syntax("The object element needs a data URL.");
            break;
        case Iframe:
            ref(a.get("src"), Role::frame);
            break;
        case Input:
            ref(a.get("src"), Role::image);
            break;
        case Track:
            ref(a.get("src"), Role::other);
            break;
        case Form:
            doc.features |= Property::Script;
            break;
        default:
            if (n.local == "embed") ref(a.get("src"), Role::object, a.get("type"));
            break;
        }
        if (a.contains("cite")) ref(a.get("cite"), Role::link);
        if (parent.tag == Object && !a.contains("hidden") && n.local != "param") parent.fallback = true;
    }

    void vector_element(QName n, Attrs a, Frame& f) {
        f.tag = n.local == "foreignObject" ? ForeignObject : n.local == "title" ? SvgTitle : Svg;
        if (media == xhtml && n.local == "svg") doc.features |= InlineSvg;
        if (depth == 1)
            doc.viewbox = !a.get("viewBox").empty() ||
                          (positive_length(a.get("width")) && positive_length(a.get("height")));
        if (n.local == "style") {
            f.tag = Style;
            start_style();
        }
        if (n.local == "script") doc.features |= Property::Script;
        auto href = a.get("href"), xlink = a.get("href", ns_xlink);
        Role role = n.local == "a"               ? Role::link
                    : n.local == "use"           ? Role::use
                    : n.local == "script"        ? Role::script
                    : n.local == "image"         ? Role::image
                    : n.local == "font-face-uri" ? Role::font
                                                 : Role::other;
        ref(href, role);
        if (xlink != href) ref(xlink, role);
        for (auto key : {"fill", "stroke", "filter", "clip-path", "mask", "marker-start", "marker-end"}) {
            auto v = trim(a.get(key));
            if (!v.starts_with("url(")) continue;
            auto close = v.find(')');
            if (close == View::npos) {
                syntax("Unterminated SVG URL.");
                continue;
            }
            auto url = trim(v.substr(4, close - 4));
            if (url.size() >= 2 && (url[0] == '\'' || url[0] == '"') && url[0] == url.back())
                url = url.substr(1, url.size() - 2);
            ref(url, Role::other);
        }
    }

    void ncx_element(View tag, Attrs a, Frame& parent, Frame& f) {
        if (depth == 1) {
            f.tag = Ncx;
            if (a.get("version") != "2005-1") syntax("Invalid NCX version.");
        } else if (tag == "navMap") {
            f.tag = NavMap;
            if (++maps != 1 || parent.tag != Ncx) syntax("Expected a single NCX navMap.");
        } else if (tag == "navPoint") {
            f.tag = NavPoint;
            ++points;
            if (parent.tag != NavPoint && parent.tag != NavMap) syntax("Misplaced NCX navigation point.");
            required(a, "id");
            if (!play_order_seen && a.contains("playOrder")) {
                play_order_seen = true;
                if (a.get("playOrder") != "1") syntax("NCX playOrder must start at 1.");
            }
        } else if (tag == "navLabel") {
            f.tag = NavLabel;
            parent.label = true;
        } else if (tag == "text")
            f.tag = Text;
        else if (tag == "pageTarget") {
            if (!one_of(a.get("type"), "front", "normal", "special")) syntax("Invalid NCX page type.");
        } else if (tag == "content") {
            f.tag = Tag::Content;
            parent.list = true;
            ref(required(a, "src"), Role::ncx_link);
        } else if (tag == "meta" && a.get("name") == "dtb:uid") {
            auto uid = required(a, "content");
            doc.save(doc.ncx_uid, trim(uid));
        }
    }

    void overlay(View tag, Attrs a, Frame& parent, Frame& f) {
        if (one_of(tag, "par", "seq") && parent.tag != Body && parent.tag != Seq)
            syntax("Expected par or seq inside body or seq.");
        if (tag == "smil") {
            if (depth != 1) syntax("Nested SMIL root.");
            f.tag = Smil;
            if (a.get("version") != "3.0") syntax("Expected SMIL 3.0.");
        } else if (tag == "body") {
            f.tag = Body;
            if (parent.tag != Smil || ++bodies != 1) syntax("Expected one body inside smil.");
        } else if (tag == "par")
            f.tag = Par;
        else if (tag == "seq")
            f.tag = Seq;
        else if (tag == "text") {
            if (parent.tag != Par || parent.label) syntax("Expected a single text element in par.");
            f.tag = Text;
            parent.label = true;
            ref(required(a, "src"), Role::overlay_text);
        } else if (tag == "audio") {
            if (parent.tag != Par || parent.list || !parent.label)
                syntax("An audio element follows text inside par.");
            parent.list = true;
            f.tag = Audio;
            ref(required(a, "src"), Role::overlay_audio);
            auto begin = clock_value(a.contains("clipBegin") ? a.get("clipBegin") : "0"sv);
            auto end = clock_value(a.get("clipEnd"));
            if (!begin || (a.contains("clipEnd") && !end)) syntax("Invalid SMIL clock value.");
            if (begin && end) {
                if (*begin > *end)
                    err("MED-008", "Audio clip ends before it begins.", pos());
                else if (*begin == *end)
                    warn("MED-009", "Zero-length audio clip.", pos());
            }
        } else if (!one_of(tag, "head", "metadata", "meta"))
            syntax("Unexpected SMIL element.");
        ref(a.get("textref", ns_epub), Role::overlay_text);
    }

    void instruction(View target, View data) override {
        if (target != "xml-stylesheet") return;
        while (!data.empty()) {
            data = trim(data);
            auto eq = data.find('=');
            if (eq == View::npos) break;
            auto key = trim(data.substr(0, eq));
            data = trim(data.substr(eq + 1));
            if (data.size() < 2 || (data.front() != '\'' && data.front() != '"')) break;
            auto end = data.find(data.front(), 1);
            if (end == View::npos) break;
            if (key == "href") {
                ref(data.substr(1, end - 1), Role::sheet);
                return;
            }
            data.remove_prefix(end + 1);
        }
        syntax("Expected href on xml-stylesheet.");
    }

    void open(QName n, Attrs a) override {
        if (audit) audit->open(depth, n, a);
        ++sequence;
        auto& parent = frames[depth - 1];
        auto& f = frames[depth];
        f = {};
        f.links = parent.links;
        f.in_dictionary = parent.dictionary || parent.in_dictionary;
        f.condensed = parent.condensed;
        f.table = parent.table;
        f.ancestors = parent.ancestors | parent.flags;
        ++parent.children;
        if (data_navigation && parent.links == Role::region) region_child(parent, n);
        if (time_depth) syntax("A time element without datetime must contain only text.");
        if (parent.tag == SvgTitle && n.uri != ns_html) syntax("SVG title element children must be XHTML.");
        if (parent.tag == ForeignObject && n.uri != ns_html)
            syntax("SVG foreignObject must contain XHTML.");
        if (depth == 1) {
            if (media == opf && (!n.is(ns_opf, "package") || !a.contains("unique-identifier"))) {
                syntax("Expected a package document with an identifier.");
                err("OPF-030", "Missing package identifier.", pos());
            }
            if ((media == xhtml && !n.is(ns_html, "html")) || (media == svg && !n.is(ns_svg, "svg")) ||
                (media == smil && !n.is(ns_smil, "smil")) || (media == ncx && !n.is(ns_ncx, "ncx"))) {
                wrong_root = true;
                syntax("Wrong root element or namespace for " + quote(media) + ".");
            }
        }
        if (n.uri == ns_html) {
            if (n.local == "aside" && has(a.get("type", ns_epub), "condensed-entry")) {
                if (!parent.dictionary_entry)
                    syntax("A condensed entry must be a direct child of a dictionary article.");
                f.condensed = true;
                if (!a.contains("hidden")) syntax("A condensed dictionary entry must be hidden.");
            }
            if (f.in_dictionary && n.local == "dfn" && !f.condensed) {
                for (size_t k = depth - 1; k > 0; --k)
                    if (frames[k].dictionary_entry) {
                        frames[k].label = true;
                        break;
                    }
            }
            html_element(n, a, parent, f);
            if (n.local == "article" && parent.dictionary) parent.has_entry = f.dictionary_entry = true;
            return;
        }
        attributes(a, f);
        if (n.uri == ns_svg) {
            if ((parent.flags & rules::Known) && n.local != "svg")
                syntax("Inline SVG must start with svg.");
            if (audit) {
                for (auto pair = a.data; *pair; pair += 2) {
                    View key(*pair);
                    if (key.starts_with("aria-") && rules::aria_ids.contains(key.substr(5)))
                        aria(key.substr(5), pair[1]);
                }
            }
            vector_element(n, a, f);
        } else if (n.uri == ns_math) {
            f.tag = Math;
            if (one_of(n.local, "mfrac", "mroot", "munder", "mover", "msup", "msub"))
                f.operands = 2;
            else if (one_of(n.local, "msubsup", "munderover"))
                f.operands = 3;
            if (one_of(media, xhtml, svg)) doc.features |= Property::Math;
            if (n.local == "math") ref(a.get("altimg"), Role::image);
            ref(a.get("href"), Role::link);
        } else if (media == ncx && n.uri == ns_ncx)
            ncx_element(n.local, a, parent, f);
        else if (media == smil && n.uri == ns_smil)
            overlay(n.local, a, parent, f);
        else if (n.is(ns_epub, "trigger") && v3) {
            warn("RSC-017", "The epub:trigger element is deprecated.", pos());
            f.tag = Foreign;
        } else if (n.is(ns_epub, "switch")) {
            f.tag = Switch;
            doc.features |= Property::Switch;
            if (v3) warn("RSC-017", "The epub:switch construct is deprecated.", pos());
        } else if (media == "application/vnd.epub.search-key-map+xml") {
            if (n.local == "search-key-group") {
                ++keys;
                ref(required(a, "href"), Role::search);
            } else if (n.local == "match" || n.local == "value")
                required(a, "value");
            else if (n.local != "search-key-map")
                syntax("Unexpected search key map element.");
        } else if (n.uri.empty() && content_type(media) && depth > 1)
            syntax("Element without an XML namespace.");
        else
            f.tag = Foreign;
    }

    void text(View s) override {
        if (!depth) return;
        if (audit) audit->text(depth, s);
        auto& frame = frames[depth];
        if (time_depth && time_text.size() <= max_token)
            time_text.append(s.substr(0, max_token + 1 - time_text.size()));
        if (styles) {
            if (style.size() + s.size() > 4 * MiB) limit("Embedded CSS exceeds 4 MiB.");
            style += s;
            return;
        }
        // Most text nodes are prose. Only test the first non-blank run for a
        // content constraint or an accessible label, and never copy prose.
        auto t = frame.tag;
        bool region_structure = data_navigation && frame.links == Role::region &&
                                (t == Nav || t == Li || (t == Span && frames[depth - 1].tag == Li));
        if (frame.direct_text) return;
        bool block_only = region_structure || t == Html || t == Head || t == Ol || t == Ul || t == Tr ||
                          t == Table || t == Rows || (frame.flags & rules::Empty) ||
                          (!v3 && (t == Body || t == Blockquote));
        if (!block_only && !navigation && frame.links != Role::region && t != Text && t != Title &&
            t != Object)
            return;
        if (!has_text(s)) return;
        frame.direct_text = frame.text = true;
        if (block_only) syntax("Text is not permitted directly in this element.");
    }

    void close(QName) override {
        if (audit) audit->close(depth);
        auto& f = frames[depth];
        auto& parent = frames[depth - 1];
        if (depth == time_depth) {
            if (!html_datetime(trim(time_text))) syntax("Expected an HTML date or time.");
            time_depth = 0;
        }
        if (styles == depth) {
            check_css(doc, path, style, style_at);
            styles = 0;
        }
        if (f.terms == Terms::terms || (f.term_group && f.terms == Terms::empty))
            syntax("Missing description in definition list.");
        if (f.tag == Picture && !f.label) syntax("Missing img in picture.");
        if (f.operands && f.children != f.operands)
            syntax("Expected " + std::to_string(f.operands) + " child elements in this MathML expression.");
        if (media == smil && (f.tag == Body || f.tag == Seq) && !f.children)
            syntax("Expected a sequence or parallel group in the media overlay.");
        if (data_navigation && f.links == Role::region) {
            if (f.tag == Nav && (!f.list || f.children != 1))
                syntax("Region navigation needs exactly one ordered list and no other children.");
            if (f.tag == Ol && !f.children) syntax("Empty region list.");
            if (f.tag == Li && !f.label) syntax("Start a region item with a link or a pair of links.");
            if (f.tag == Span && parent.tag == Li && f.children != 2)
                syntax("A paired region needs exactly two links.");
            if (f.tag == A && f.text)
                warn("RSC-017", "Avoid text labels in region navigation links.", pos());
        } else if (navigation && f.links != Role::link && f.links != Role::region) {
            if (f.tag == Nav && !f.list) syntax("Missing navigation list.");
            if (f.tag == Ol && !f.children) syntax("Empty navigation list.");
            if (f.tag == Li && (!f.label || (f.fallback && !f.list))) syntax("Incomplete navigation item.");
            if ((((f.tag == A || f.tag == Span) && parent.tag == Li) || (f.flags & rules::Heading)) &&
                !f.text)
                syntax("Empty navigation label.");
        }
        if (f.tag == Details && !f.children) syntax("Missing details summary.");
        if (!v3 &&
            (f.tag == Blockquote || f.tag == Body || f.tag == Dl || f.tag == Table || f.tag == Ol ||
             f.tag == Ul) &&
            !f.children)
            syntax("Expected block content.");
        if (f.tag == NavPoint && (!f.label || !f.list))
            syntax("An NCX point needs a label and destination.");
        if (f.tag == Title && v3 && !f.text) syntax("An XHTML title cannot be empty.");
        if (f.tag == Object && f.reference != missing && (f.fallback || f.text))
            doc.refs[f.reference].fallback = true;
        if (f.dictionary && !f.has_entry) syntax("A dictionary needs an article child.");
        if (f.dictionary_entry && !f.label) syntax("Dictionary articles require a definition term.");
        if (f.tag == Par && !f.label) syntax("Missing text reference in SMIL par.");
        if (f.text && (navigation || f.links == Role::region)) parent.text = true;
    }

    void finish() override {
        // Don't ask for a title, body, or navigation on an unrelated root.
        if (wrong_root) return;
        for (auto [id_position, order] : aliases) *id_position = order;
        if (audit) audit->finish(navigation, doc.landmarks);
        for (const auto& [target, where, table] : header_targets) {
            auto it = table_headers.find(target);
            if (it == table_headers.end() || it->second != table)
                err("RSC-005", "Expected header ID " + quote(target) + " on a th in this table.", where);
        }
        for (const auto& [target, where] : local_targets)
            if (!doc.ids.contains(target))
                err("RSC-005", "No local ID " + quote(target) + " for this ARIA attribute.", where);
        if (media == xhtml) {
            if (!heads || !bodies) syntax("XHTML requires head and body.");
            if (!titles) {
                if (v3)
                    warn("RSC-017", "Add a title to the document head.");
                else
                    syntax("Missing EPUB 2 document title.");
            }
            if (navigation && (doc.toc != 1 || doc.page_lists > 1 || doc.landmarks > 1))
                syntax(
                    "A navigation document needs one toc and at most one page-list and landmarks section.");
        } else if (media == ncx && (!maps || !points))
            syntax("Missing NCX navMap or navigation point.");
        else if (media == "application/vnd.epub.search-key-map+xml" && !keys)
            syntax("Missing search key groups.");
        else if (media == smil && !bodies)
            syntax("Missing SMIL body.");
    }
};
} // namespace

void read_content(Archive& arc, Xml& xml, const Item& item, bool v3, Summary& doc,
                  std::optional<View> loaded) {
    DocumentReader visitor(item, v3, doc);
    doc.parsed = xml.parse(arc, *item.entry, visitor, loaded) && !visitor.wrong_root;
}
} // namespace lint
