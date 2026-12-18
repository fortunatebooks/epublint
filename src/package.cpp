#include "book.hpp"
#include "accessibility.hpp"
#include "metadata.hpp"
#include "semantics.hpp"

#include <cmath>

namespace lint {
namespace {
bool uuid(View s) {
    if (s.size() != 36) return false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-') return false;
        } else if (!digit(s[i]) && !(lower(s[i]) >= 'a' && lower(s[i]) <= 'f'))
            return false;
    }
    return true;
}

bool media_syntax(View type) {
    auto slash = type.find('/');
    return slash && slash != View::npos && slash + 1 < type.size() &&
           type.find('/', slash + 1) == View::npos && type.find_first_of("\t\r\n ;") == View::npos;
}

constexpr std::pair<View, u32> properties[] = {
    {"nav", Nav},       {"cover-image", Cover},       {"mathml", Math},   {"scripted", Script},
    {"svg", InlineSvg}, {"remote-resources", Remote}, {"switch", Switch}, {"data-nav", DataNav}};

struct PackageReader final : Visitor {
    Coverage& coverage;
    Package& book;
    Budget& budget;
    Map<Pos> ids;
    Set prefixes;

    struct Duration {
        double seconds;
        Pos where;
    };

    Map<Duration> durations;
    double total_seconds = 0;
    Pos total_at;
    bool durations_valid = true;
    Map<std::string> refinements;
    AccessMetadata access;
    Metadata facts;
    std::vector<std::pair<std::string, Pos>> fallback_styles;
    std::vector<std::pair<std::string, Pos>> refined;
    std::string unique, element, value, id, property, scheme, section, page_map;
    std::optional<std::string> refines;
    Pos at;
    unsigned titles = 0, languages = 0, identifiers = 0, modified = 0, nav = 0, covers = 0, phase = 0;
    unsigned metadata = 0, manifest = 0, spine = 0, dates = 0, children = 0, data_nav = 0;
    bool unexpected_text = false;
    bool duration = false, unknown_version = false, has_ncx = false, roll = false;

    PackageReader(Report& report, Package& pkg, Budget& b)
        : Visitor({report, pkg.path}, opf, true), coverage(report.coverage), book(pkg), budget(b) {}

    void prefixes_in(View s) {
        if (s.empty()) return;
        if (trim(s) != s) err("OPF-004", "Unexpected whitespace around prefix declarations.", pos());
        s = trim(s);
        while (!s.empty()) {
            auto colon = s.find(':');
            if (colon == View::npos) {
                err("OPF-004c", "Expected a colon after a prefix.", pos());
                break;
            }
            auto key = s.substr(0, colon);
            if (key.empty())
                err("OPF-004a", "Missing vocabulary prefix.", pos());
            else if (!ncname(key))
                err("OPF-004b", "Invalid vocabulary prefix.", pos());
            if (key == "_") err("OPF-007a", "The underscore prefix is reserved.", pos());
            if (key == "xsd") warn("OPF-086c", "The xsd prefix is deprecated.", pos());
            s.remove_prefix(colon + 1);
            if (!s.empty() && !space(s[0]))
                err("OPF-004d", "Separate a prefix from its URI with a space.", pos());
            while (!s.empty() && space(s[0])) s.remove_prefix(1);
            auto uri = s.substr(0, s.find_first_of(" \t\r\n"));
            if (uri.empty())
                err("OPF-005", "A vocabulary URI is required.", pos());
            else if (uri.find(':') == View::npos)
                err("OPF-006", "Use an absolute vocabulary URI.", pos());
            if (one_of(uri, "http://idpf.org/epub/vocab/package/meta/#",
                       "http://idpf.org/epub/vocab/package/link/#",
                       "http://idpf.org/epub/vocab/package/item/#",
                       "http://idpf.org/epub/vocab/package/itemref/#"))
                err("OPF-007b", "Do not redeclare a default package vocabulary.", pos());
            else if (uri == ns_dc)
                err("OPF-007c", "Do not bind a prefix to the Dublin Core elements namespace.", pos());
            else if (!uri.empty())
                prefixes.emplace(key);
            if (log.accessibility) access.bind(key, uri);
            s.remove_prefix(uri.size());
            while (!s.empty() && space(s[0])) s.remove_prefix(1);
        }
    }

    void check_prefix(View term) {
        auto n = term.find(':');
        if (n == View::npos) return;
        auto key = term.substr(0, n);
        if (!prefixes.contains(key) && !one_of(key, "a11y", "dcterms", "marc", "media", "onix", "rendition",
                                               "schema", "xsd", "calibre", "msv", "prism"))
            err("OPF-028", "Undefined vocabulary prefix " + quote(key) + ".", pos());
    }

    void package(QName n, Attrs a) {
        auto ver = a.get("version");
        if (!n.is(ns_opf, "package") || (ver != "3.0" && ver != "2.0")) {
            err("OPF-001", "Expected an OPF package with version 2.0 or 3.0.", pos());
            unknown_version = true;
        }
        book.v3 = v3 = ver != "2.0";
        if (!unknown_version) {
            coverage.start(Check::accessibility);
            if (v3)
                unprefixed(a, "package", "version", "unique-identifier", "id", "dir", "prefix");
            else
                unprefixed(a, "package", "version", "unique-identifier", "id");
        }
        unique = trim(a.get("unique-identifier"));
        if (unique.empty()) err("OPF-048", "The package needs a unique-identifier.", pos());
        if (log.accessibility && v3 && !unknown_version && trim(a.get("lang", ns_xml)).empty())
            warn("A11Y-020", "Consider declaring the language of the metadata with xml:lang on package.",
                 pos());
        if (v3) prefixes_in(a.get("prefix"));
        if (!a.get("lang", ns_xml).empty() && !language(a.get("lang", ns_xml)))
            err("OPF-092", "Invalid language tag on package.", pos());
        if (a.contains("dir") && !one_of(a.get("dir"), "auto", "ltr", "rtl"))
            syntax("Invalid package direction.");
    }

    void group(QName n, Attrs a) {
        section = n.local;
        children = 0;
        if (n.uri != ns_opf) {
            syntax("A package child uses the wrong namespace.");
            return;
        }
        if (section == "metadata") {
            if (log.accessibility) access.at = pos();
            if (++metadata != 1 || phase) syntax("Metadata must appear once, before the manifest.");
            if (v3 && *a.data) syntax("The metadata element does not take attributes.");
            phase = 1;
        } else if (section == "manifest") {
            unprefixed(a, "manifest", "id");
            if (++manifest != 1 || phase != 1) syntax("The manifest must follow metadata.");
            phase = 2;
        } else if (section == "spine") {
            if (++spine != 1 || phase != 2) syntax("The spine must follow the manifest.");
            phase = 3;
            if (v3)
                unprefixed(a, "spine", "toc", "id", "page-progression-direction", "page-map");
            else
                unprefixed(a, "spine", "toc", "id", "page-map");
            book.toc = trim(a.get("toc"));
            if (!v3 && book.toc.empty()) syntax("EPUB 2 requires a spine toc attribute.");
            if (a.contains("page-map")) {
                page_map = a.get("page-map");
                syntax("Non-standard page-map attribute.");
            }
            if (a.contains("page-progression-direction") &&
                !one_of(a.get("page-progression-direction"), "ltr", "rtl", "default"))
                syntax("Unknown page progression direction.");
        } else if (section == "guide" || section == "tours" || section == "collection" ||
                   section == "bindings") {
            if (phase < 3) syntax("This element must follow the spine.");
            if (section == "tours" && v3) syntax("Tours are not supported in EPUB 3.");
            if (section == "bindings") {
                if (v3)
                    warn("RSC-017", "The bindings element is deprecated.", pos());
                else
                    syntax("Bindings require EPUB 3.");
            }
            if (section == "collection") {
                unprefixed(a, "collection", "dir", "id", "role");
                auto role = required(a, "role");
                if (one_of(role, "index-group", "manifest"))
                    syntax("This collection must be nested in a parent collection.");
                budget.charge(role.size());
                book.collections.push_back({std::string(role), pos(), {}, false, false});
            }
        } else
            syntax("Unexpected package element " + quote(section) + ".");
    }

    void start_metadata(QName n, Attrs a) {
        at = pos();
        id = trim(a.get("id"));
        value.clear();
        property.clear();
        refines.reset();
        scheme.clear();
        if (n.uri == ns_dc) {
            element = n.local;
            if (v3 && !one_of(n.local, "identifier", "language"))
                unprefixed(a, n.local, "id", "dir");
            else
                unprefixed(a, n.local, "id");
            if (v3 && !id.empty()) facts.kinds.emplace(id, element);
            if (v3 && n.local == "date" && ++dates > 1) syntax("Use at most one dc:date in EPUB 3.");
            if (auto role = a.get("role", ns_opf); !v3 && role.data() && !marc_role(role))
                err("OPF-052", "Expected a MARC relator code.", at);
            if (!one_of(n.local, "title", "identifier", "language", "date", "subject", "source", "creator",
                        "contributor", "description", "publisher", "rights", "format", "relation",
                        "coverage", "type"))
                syntax("Unknown Dublin Core metadata element.");
            scheme = a.get("scheme", ns_opf);
            if (a.contains("file-as", ns_opf) && (v3 || !one_of(element, "creator", "contributor")))
                syntax("The file-as attribute is only allowed for EPUB 2 creators and contributors.");
            return;
        }
        if (n.is(ns_opf, "link") && v3) {
            link(a, false);
            return;
        }
        if (!n.is(ns_opf, "meta")) {
            syntax("Unexpected metadata child.");
            return;
        }
        element = "meta";
        if (a.contains("property") && v3) {
            unprefixed(a, "meta", "id", "dir", "property", "refines", "scheme");
            property = required(a, "property");
            if (!id.empty()) facts.kinds.emplace(id, property);
            if (auto code = a.get("scheme"); code.data()) {
                if (code.starts_with("xsd:")) warn("OPF-086c", "The xsd prefix is deprecated.", pos());
                if (code.find_first_of(" \r\n\t") != View::npos) {
                    err("OPF-025", "Supply one vocabulary term for scheme.", at);
                    syntax("A scheme cannot be a list.");
                } else if (code.find(':') == View::npos)
                    err("OPF-027", "Use a prefixed vocabulary term for scheme.", at);
                else
                    check_prefix(code);
            }
            check_prefix(property);
            if (property.find(' ') != View::npos)
                err("OPF-025", "A meta element must describe one property.", at);
            if (auto ref = a.get("refines"); ref.data()) {
                refines.emplace(ref);
                if (ref.size() < 2 || ref.front() != '#')
                    syntax("refines must point to a package ID.");
                else {
                    refined.emplace_back(refines->substr(1), at);
                    if (!id.empty()) refinements.emplace(id, refines->substr(1));
                }
            }
        } else {
            unprefixed(a, "meta", "id", "name", "content", "scheme");
            required(a, "name");
            if (!v3 && log.accessibility) access.observe(a.get("name"), a.get("content"));
            if (!a.contains("content")) syntax("Expected a content attribute on meta.");
        }
    }

    void metadata_value() {
        auto s = trim(value);
        if (element == "title")
            ++titles;
        else if (element == "language") {
            ++languages;
            if (!s.empty() && !language(s))
                err("OPF-092", "Malformed publication language " + quote(s) + ".", at);
        } else if (element == "identifier") {
            ++identifiers;
            if (id == unique && !id.empty()) book.uid = s;
            bool urn = s.size() >= 9 && ieq(s.substr(0, 9), "urn:uuid:");
            if ((urn || ieq(scheme, "uuid")) && !uuid(urn ? s.substr(9) : s))
                warn("OPF-085", "The identifier is labelled as a UUID but does not have UUID syntax.", at);
        } else if (element == "date" && !s.empty() && !date_time(s, false)) {
            // Older export tools have emitted hour 24 with nonzero minutes. Flag
            // these legacy timestamps for review even where readers accept them.
            auto corrected = std::string(s);
            bool day_end = s.size() > 13 && s.substr(10, 3) == "T24";
            if (day_end) corrected.replace(11, 2, "00");
            if (v3 || (day_end && date_time(corrected, false)))
                warn("OPF-053", "Use an ISO date in dc:date.", at);
            else
                err("OPF-054", "Invalid EPUB 2 date.", at);
        } else if (element == "type") {
            book.dictionary |= s == "dictionary";
            book.edupub |= s == "edupub";
            book.preview |= s == "preview";
            book.index |= s == "index";
        } else if (element == "source")
            book.source = s;
        else if (element == "meta") {
            if (property.empty()) return;
            if (log.accessibility && !refines) access.observe(property, s);
            facts.property(*this, property, refines, s, at);
            if (property == "dcterms:modified") {
                if (!refines) ++modified;
                if (!date_time(s, true))
                    err("RSC-005", "Use UTC YYYY-MM-DDThh:mm:ssZ for dcterms:modified.", at);
            } else if (property == "rendition:layout") {
                roll = s == "roll";
                book.fixed = s == "pre-paginated" || roll;
            } else if (property == "source-of" && s == "pagination")
                book.pagination_source = true;
            else if (property == "media:duration") {
                auto seconds = clock_value(s);
                if (!seconds || s.starts_with("npt=")) {
                    err("RSC-005", "Invalid media overlay duration.", at);
                    durations_valid = false;
                }
                if (!refines) {
                    if (duration) {
                        syntax("Provide only one total duration.");
                        durations_valid = false;
                    }
                    duration = true;
                    total_seconds = seconds.value_or(0);
                    total_at = at;
                } else if (refines->starts_with('#') && refines->size() > 1) {
                    if (!durations.emplace(refines->substr(1), Duration{seconds.value_or(0), at}).second) {
                        err("RSC-005", "Provide only one duration for this media overlay.", at);
                        durations_valid = false;
                    }
                }
            } else if (property == "media:active-class")
                book.active_class = s;
            else if (property == "media:playback-active-class")
                book.playback_class = s;
        }
        if (s.empty()) {
            if (v3 || element == "identifier")
                err("RSC-005", "Empty " + quote(element) + " metadata.", at);
            else if (element == "date")
                err("OPF-054", "Empty EPUB 2 date.", at);
            else if (element == "title" || element == "language")
                warn("OPF-055", "Empty " + quote(element) + " metadata.", at);
        }
    }

    void item(Attrs a) {
        if (book.items.size() >= max_entries) limit("Too many manifest items.");
        if (v3)
            unprefixed(a, "item", "id", "href", "media-type", "properties", "fallback", "media-overlay");
        else
            unprefixed(a, "item", "id", "href", "media-type", "fallback", "fallback-style",
                       "required-namespace", "required-modules");
        auto key = trim(required(a, "id")), href = required(a, "href");
        // Codec parameters affect playback support, but never the choice
        // of the parser, the cache key for that parser, or link semantics.
        Item resource;
        resource.type = lowercase(trim(required(a, "media-type")));
        resource.supported = supported_media(resource.type);
        if (auto semi = resource.type.find(';'); semi != std::string::npos)
            resource.type.resize(trim(View(resource.type).substr(0, semi)).size());
        const View type = resource.type;
        if (!media_syntax(type)) syntax("Invalid media-type.");
        if (!v3 && type == "text/html") warn("OPF-035", "Use application/xhtml+xml for XHTML.", pos());
        auto target = resolve(*this, pos(), path, href, v3);
        if (target.has_hash) err("OPF-091", "A manifest URL must not have a fragment.", pos());
        if (target.scheme == Scheme::data) {
            err("RSC-029", "A data URL cannot be a manifest entry.", pos());
            target = Target{{}, {}, Scheme::invalid};
        }
        if (target.path == path) err("OPF-099", "The package cannot list itself in the manifest.", pos());
        if (target.path == "mimetype")
            err("PKG-025", "The mimetype file cannot be a publication resource.", pos());
        if (target.path.starts_with("META-INF/"))
            err("PKG-025", "Move publication resources out of META-INF.", pos());
        resource.id = key;
        resource.path = std::move(target.path);
        resource.remote = !target.local();
        resource.pos = pos();
        has_ncx |= type == ncx;
        if (auto style = a.get("fallback-style"); !v3 && style.data())
            fallback_styles.emplace_back(style, pos());
        resource.fallback = trim(a.get("fallback"));
        resource.overlay = trim(a.get("media-overlay"));
        words(a.get("properties"), [&](View token) {
            for (auto [keyword, bit] : properties) {
                if (keyword != token) continue;
                if (resource.properties & bit) syntax("Repeated manifest property.");
                resource.properties |= bit;
                if (bit == Nav) ++nav;
                if (bit == Cover) ++covers;
                if (bit == DataNav) ++data_nav;
                if (((bit == Nav || bit == InlineSvg || bit == DataNav) && type != xhtml) ||
                    (bit == Cover && !type.starts_with("image/")) ||
                    ((bit == Math || bit == Script || bit == Switch) && !content_type(type)))
                    err("OPF-012", "Property " + quote(token) + " does not apply to " + quote(type) + ".",
                        pos());
                return;
            }
            if (one_of(token, "dictionary", "glossary", "index", "search-key-map")) {
                if (token == "index") resource.properties |= Index;
                if (token == "search-key-map" && !resource.path.ends_with(".xml"))
                    warn("OPF-080", "Use the .xml extension for search key maps.", pos());
                return;
            }
            if (token.find(':') == View::npos || token.starts_with("rendition:"))
                err("OPF-027", "Unknown manifest property " + quote(token) + ".", pos());
            else
                check_prefix(token);
        });
        auto index = u32(book.items.size());
        // A failed resolution has no path. Keep the ID for spine checks, but
        // never let unrelated failures collide on the empty string.
        if (target.scheme != Scheme::invalid && !book.by_path.emplace(resource.path, index).second)
            err("OPF-074", "Repeated manifest resource " + quote(resource.path) + ".", pos());
        book.by_id.emplace(key, index);
        budget.charge(resource.path.size() + resource.id.size() + resource.type.size() +
                      resource.overlay.size() + resource.fallback.size());
        book.items.push_back(std::move(resource));
    }

    void itemref(Attrs a) {
        if (v3)
            unprefixed(a, "itemref", "idref", "id", "linear", "properties");
        else
            unprefixed(a, "itemref", "idref", "id", "linear");
        auto key = trim(required(a, "idref"));
        if (!ncname(key)) syntax("Invalid spine idref.");
        auto linear = a.get("linear");
        if (linear.data() && !one_of(linear, "yes", "no")) syntax("linear must be yes or no.");
        auto props = a.get("properties");
        u32 override_groups = 0;
        u32 positions = 0;
        words(props, [&](View property_name) {
            if (property_name.starts_with("rendition:")) {
                auto name = property_name.substr(10);
                if (!one_of(name, "flow-auto", "flow-paginated", "flow-scrolled-continuous",
                            "flow-scrolled-doc", "layout-pre-paginated", "layout-reflowable",
                            "orientation-auto", "orientation-landscape", "orientation-portrait",
                            "spread-auto", "spread-both", "spread-landscape", "spread-none",
                            "spread-portrait", "page-spread-center", "page-spread-left",
                            "page-spread-right", "align-x-center"))
                    err("OPF-027", "Unknown rendition override " + quote(property_name) + ".", pos());
            }
            // The prefixed and unprefixed spellings may coexist for compatibility.
            if (one_of(property_name, "page-spread-left", "rendition:page-spread-left")) positions |= 1;
            if (one_of(property_name, "page-spread-right", "rendition:page-spread-right")) positions |= 2;
            if (property_name == "rendition:page-spread-center") positions |= 4;
            for (auto [prefix, bit] : {std::pair{"rendition:flow-"sv, 1u},
                                       {"rendition:orientation-"sv, 2u},
                                       {"rendition:spread-"sv, 4u},
                                       {"rendition:layout-"sv, 8u}}) {
                if (property_name.starts_with(prefix)) {
                    if (override_groups & bit) syntax("Repeated or conflicting rendition override.");
                    override_groups |= bit;
                }
            }
            if (one_of(property_name, "rendition:align-x-center", "rendition:spread-portrait"))
                warn("OPF-086", "The " + quote(property_name) + " override is deprecated.", pos());
            if (!one_of(property_name, "page-spread-left", "page-spread-right") &&
                property_name.find(':') == View::npos)
                err("OPF-027", "Unknown spine property " + quote(property_name) + ".", pos());
            else
                check_prefix(property_name);
        });
        if (has(props, "page-spread-left") && has(props, "page-spread-right"))
            err("OPF-011", "An item cannot be on both facing pages.", pos());
        else if (positions && (positions & (positions - 1)))
            syntax("Conflicting page spread positions.");
        std::optional<bool> fixed;
        if (has(props, "rendition:layout-pre-paginated")) fixed = true;
        if (has(props, "rendition:layout-reflowable")) {
            if (roll)
                syntax("A roll layout cannot be overridden as reflowable.");
            else if (!fixed.has_value())
                // A conflicting pair already has a syntax error. Keep checking
                // the fixed-layout constraints regardless of token order.
                fixed = false;
        }
        budget.charge(key.size());
        book.spine.push_back({std::string(key), pos(), linear != "no", fixed});
    }

    void link(Attrs a, bool guide) {
        if (guide)
            unprefixed(a, "reference", "href", "type", "title");
        else
            unprefixed(a, "link", "href", "hreflang", "id", "media-type", "properties", "refines", "rel");
        auto href = required(a, "href");
        auto target = resolve(*this, pos(), path, href, v3);
        if (target.scheme == Scheme::data) err("RSC-029", "Package links cannot use data URLs.", pos());
        if (!guide) {
            auto rel = required(a, "rel");
            if (!a.get("hreflang").empty() && !language(a.get("hreflang")))
                err("OPF-092", "Invalid hreflang.", pos());
            bool record = has(rel, "record"), voicing = has(rel, "voicing");
            if (record && a.contains("refines")) syntax("Record links must describe the publication.");
            if (voicing && !a.contains("refines"))
                syntax("A voicing link must refine a metadata property.");
            auto type = a.get("media-type");
            if ((record || voicing) && type.empty())
                err("OPF-094", "A record or voicing link requires a media type.", pos());
            if (voicing && !type.empty() && !type.starts_with("audio/"))
                err("OPF-095", "Expected an audio media type for voicing.", pos());
            if (a.contains("properties")) {
                words(required(a, "properties"), [&](View term) {
                    if (term == "onix") return;
                    if (term.find(':') == View::npos)
                        err("OPF-027", "Unknown link property " + quote(term) + ".", pos());
                    else
                        check_prefix(term);
                });
            }
            words(rel, [&](View term) {
                if (term.find(':') != View::npos) check_prefix(term);
                if (term.starts_with("a11y:") && !accessibility_term(term))
                    err("OPF-027", "Unknown accessibility link term.", pos());
            });
            if (has(rel, "alternate") && rel != "alternate") err("OPF-089", "Use alternate alone.", pos());
            if (target.local() && !a.contains("media-type"))
                err("OPF-093", "Local metadata links need a media-type.", pos());
            if (target.path == path) err("OPF-098", "Metadata links cannot target the package.", pos());
            if (one_of(rel, "onix-record", "marc21xml-record", "mods-record", "xmp-record",
                       "xml-signature"))
                warn("OPF-086", "Deprecated metadata link relation.", pos());
        }
        if (target.local()) {
            budget.charge(target.path.size());
            book.links.push_back({std::move(target.path), pos(), guide, target.has_hash});
        }
    }

    void open(QName n, Attrs a) override {
        unexpected_text = false;
        if (auto key = trim(a.get("id")); key.data()) {
            if (!ncname(key)) syntax("An OPF id must be an XML name without a colon.");
            auto [first, added] = ids.emplace(key, pos());
            if (!added) {
                if (first->second.line) {
                    err("RSC-005", "Package ID " + quote(key) + " is used more than once.", first->second);
                    first->second = {};
                }
                syntax("Duplicate package ID " + quote(key) + ".");
            }
            budget.charge(key.size());
        }
        if (depth == 1) {
            package(n, a);
            return;
        }
        if (unknown_version) return;
        if (v3 && !a.get("lang", ns_xml).empty() && !language(a.get("lang", ns_xml)))
            err("OPF-092", "Invalid xml:lang on package element.", pos());
        if (depth == 2) {
            group(n, a);
            return;
        }
        if (depth == 3) {
            ++children;
            if (section == "metadata")
                start_metadata(n, a);
            else if (section == "collection" && !book.collections.empty()) {
                auto& collection = book.collections.back();
                if (n.is(ns_opf, "link")) {
                    auto target = resolve(*this, pos(), path, required(a, "href"));
                    if (collection.role == "preview" && target.fragment.starts_with("epubcfi("))
                        err("OPF-076", "Preview links cannot use EPUB CFI fragments.", pos());
                    budget.charge(target.path.size() + target.fragment.size());
                    collection.links.push_back(
                        {std::move(target.path), std::move(target.fragment), pos(), target.local()});
                } else if (n.is(ns_opf, "collection")) {
                    auto sub = required(a, "role");
                    if (sub == "manifest") collection.manifest = true;
                    if (collection.role == "index" && sub != "index-group")
                        syntax("Only index-group collections may occur inside an index.");
                }
            } else if (section == "manifest") {
                if (n.is(ns_opf, "item"))
                    item(a);
                else
                    syntax("Expected item in manifest.");
            } else if (section == "spine") {
                if (n.is(ns_opf, "itemref"))
                    itemref(a);
                else
                    syntax("Expected itemref in spine.");
            } else if (section == "guide") {
                if (n.is(ns_opf, "reference"))
                    link(a, true);
                else
                    syntax("Expected guide reference.");
            }
        } else if (section == "collection" && !book.collections.empty() && depth == 4 &&
                   n.is(ns_dc, "identifier"))
            book.collections.back().identifier = true;
        else if (section == "collection" && !book.collections.empty() &&
                 book.collections.back().role == "index" && n.is(ns_opf, "collection"))
            syntax("An index-group cannot contain more collections.");
        else if (one_of(section, "manifest", "spine", "metadata", "guide"))
            syntax("Unexpected nested element in " + quote(section) + ".");
    }

    void text(View s) override {
        if (depth == 3 && section == "metadata") {
            if (value.size() + s.size() > MiB) limit("Metadata value exceeds 1 MiB.");
            value += s;
        } else if (!unexpected_text && depth <= 3 && one_of(section, "manifest", "spine", "guide") &&
                   !trim(s).empty()) {
            // One diagnostic per run of text, independent of the reader's chunks.
            unexpected_text = true;
            auto at_text = pos();
            for (auto ch : s) {
                if (!space(ch)) break;
                if (ch == '\n') {
                    ++at_text.line;
                    at_text.column = 1;
                } else {
                    ++at_text.column;
                }
            }
            err("RSC-005", "Unexpected text in the package structure.", at_text);
        }
    }

    void close(QName) override {
        unexpected_text = false;
        if (depth == 3 && section == "metadata" && !element.empty()) {
            metadata_value();
            element.clear();
        }
        if (depth == 2) {
            if (!children && one_of(section, "guide", "tours")) syntax("Empty " + section + " element.");
            section.clear();
        }
    }

    void finish() override;
};

void PackageReader::finish() {
    if (unknown_version) return;
    // Without a manifest there's no publication inventory to inspect.
    if (!manifest || book.items.empty()) coverage.interrupt(Check::package);
    if (!metadata || !manifest || !spine)
        syntax("A package needs metadata, manifest and spine, in that order.");
    if (!titles || !languages || !identifiers) syntax("Include dc:title, dc:language and dc:identifier.");
    if (!unique.empty() && book.uid.empty())
        err("OPF-030", "unique-identifier must select a dc:identifier.");
    if (manifest && book.items.empty()) syntax("The manifest needs at least one item.");
    if (spine && book.spine.empty()) syntax("The spine needs at least one itemref.");
    if (v3 && modified != 1) syntax("Provide exactly one unrefined dcterms:modified timestamp.");
    if (log.accessibility && metadata) access.finish(*this);
    facts.finish(*this);
    if (v3 && has_ncx && book.toc.empty()) syntax("Set the spine toc attribute when providing an NCX.");
    if (book.edupub && !facts.accessibility) syntax("EDUPUB requires a declared accessibility feature.");
    for (const auto& [target, where] : fallback_styles) {
        if (!book.identifier(target)) err("OPF-041", "Unknown fallback-style identifier.", where);
    }
    if (v3 && nav != 1) syntax("Exactly one manifest item must have the nav property.");
    if (data_nav > 1) syntax("At most one data navigation document is allowed.");
    if (book.preview) {
        if (book.source.empty())
            warn("RSC-017", "Identify the source of the preview.");
        else if (book.source == book.uid)
            syntax("A preview must identify a different source publication.");
    }
    for (const auto& collection : book.collections) {
        auto kind = View(collection.role);
        if (kind == "preview" && (!collection.manifest || collection.links.empty()))
            err("RSC-005", "A preview needs a manifest collection and content links.", collection.pos);
        if (kind == "distributable-object" && (!collection.identifier || !collection.manifest))
            err("RSC-005", "A distributable object needs an identifier and a manifest.", collection.pos);
        unsigned search_maps = 0;
        for (const auto& link : collection.links) {
            auto dest = book.find(link.path);
            if (kind == "preview" && (!dest || !content_type(dest->type)))
                err("OPF-075", "Previews must reference content documents.", link.pos);
            if (kind == "index" && (!dest || dest->type != xhtml))
                err("OPF-071", "An index collection must reference XHTML.", link.pos);
            if (kind == "dictionary") {
                if (!dest)
                    err("OPF-081", "Missing dictionary resource.", link.pos);
                else if (dest->type == "application/vnd.epub.search-key-map+xml")
                    ++search_maps;
                else if (dest->type != xhtml)
                    err("OPF-084", "Unexpected dictionary resource type.", link.pos);
            }
        }
        if (kind == "dictionary" && search_maps != 1)
            err(search_maps ? "OPF-082" : "OPF-083", "A dictionary collection requires one search key map.",
                collection.pos);
    }
    if (covers > 1) syntax("Only one cover-image is permitted.");
    if (!page_map.empty() && !book.identifier(page_map))
        warn("OPF-063", "The referenced page map is absent.");
    for (const auto& [key, p] : refined)
        if (!ids.contains(key)) err("RSC-005", "Metadata refines an unknown ID " + quote(key) + ".", p);
    // Each refinement and fallback has at most one successor. Three colours avoid
    // traversing long chains for every start node, or recursing on untrusted input.
    Map<unsigned char> marks;
    for (const auto& [first, _] : refinements) {
        View key = first;
        std::vector<View> trail;
        for (;;) {
            auto found = refinements.find(key);
            if (found == refinements.end()) break;
            auto& state = marks[found->first];
            if (state) {
                if (state == 1) err("OPF-065", "Circular metadata refinement.");
                break;
            }
            state = 1;
            trail.push_back(key);
            key = found->second;
        }
        for (auto k : trail) marks.find(k)->second = 2;
    }
    if (!book.toc.empty()) {
        auto toc = book.identifier(book.toc);
        if (!toc) {
            err("OPF-049", "Unknown spine toc ID " + quote(book.toc) + ".");
            syntax("The toc attribute must reference an NCX resource.");
        } else if (toc->type != ncx)
            err("OPF-050", "The spine toc must identify an NCX.");
    }
    long double overlay_seconds = 0;
    size_t overlays = 0;
    for (auto& item : book.items) {
        if (!item.fallback.empty()) {
            auto target = book.by_id.find(item.fallback);
            if (target == book.by_id.end())
                err("OPF-040", "Unknown fallback " + quote(item.fallback) + ".", item.pos);
            else
                item.next = target->second;
        }
        if (!item.overlay.empty()) {
            auto overlay = book.identifier(item.overlay);
            if (!overlay || overlay->type != smil || !content_type(item.type))
                err("RSC-005", "media-overlay must reference a SMIL item from a content document.",
                    item.pos);
        }
        if (v3 && item.type == smil) {
            ++overlays;
            auto found_duration = durations.find(item.id);
            if (!duration || found_duration == durations.end()) {
                err("RSC-005", "Media overlays require individual and total duration metadata.", item.pos);
                durations_valid = false;
            } else
                overlay_seconds += found_duration->second.seconds;
        }
    }
    for (const auto& [key, value_at] : durations) {
        // An unknown package ID was reported with the other refinements above.
        auto* target = book.identifier(key);
        if (ids.contains(key) && (!target || target->type != smil))
            err("RSC-005", "A duration must refine a media overlay.", value_at.where);
    }
    // EPUB 3.3 permits one second of rounding error in either direction.
    if (overlays && durations_valid && std::abs(overlay_seconds - total_seconds) > 1.0L + 1e-9L)
        warn("MED_016", "Total duration differs from the sum of the media overlays by more than a second.",
             total_at);
    auto& items = book.items;
    std::vector<unsigned char> state(items.size(), 0);
    std::vector<u32> trail;
    for (u32 i = 0; i < items.size(); ++i) {
        if (state[i]) continue;
        auto node = i;
        trail.clear();
        while (node != missing && !state[node]) {
            trail.push_back(node);
            state[node] = 1;
            node = items[node].next;
        }
        if (node != missing && state[node] == 1)
            err("OPF-045", "Circular fallback chain starting at " + quote(items[node].id) + ".",
                items[node].pos);
        while (!trail.empty()) {
            u32 current = trail.back();
            trail.pop_back();
            auto& r = items[current];
            if (r.next != missing) {
                auto& target = items[r.next];
                r.fallback_content = content_type(target.type) || target.fallback_content;
                r.fallback_core = target.supported || target.fallback_core;
            }
            state[current] = 2;
        }
    }
    u32 order = 0;
    bool any_linear = false;
    for (auto& ref : book.spine) {
        auto item = book.identifier(ref.id);
        any_linear |= ref.linear;
        if (!item) {
            err("OPF-049", "No manifest item with id " + quote(ref.id) + ".", ref.pos);
            continue;
        }
        if (item->order != missing) {
            if (!v3)
                err("OPF-034", "Repeated EPUB 2 spine entry " + quote(ref.id) + ".", ref.pos);
            else
                err("RSC-005", "A manifest item can occur only once in the spine.", ref.pos);
            continue;
        }
        item->order = order++;
        item->in_spine = true;
        item->linear = ref.linear;
        item->fixed = ref.fixed.value_or(book.fixed);
        if (item->properties & DataNav)
            warn("OPF-077", "Keep the data navigation document out of the spine.", ref.pos);
        if (!content_type(item->type) && !item->fallback_content &&
            (v3 || item->type != "application/x-dtbook+xml")) {
            if (item->type == ncx || item->type == css)
                err("OPF-042", "This media type cannot appear in the spine.", ref.pos);
            else if (item->type != "text/html")
                err(item->next == missing ? "OPF-043" : "OPF-044",
                    "A spine resource needs an XHTML or SVG fallback.", ref.pos);
        }
    }
    if (!any_linear && !book.spine.empty()) err("OPF-033", "The spine needs at least one linear item.");
    // Carry layout through fallback chains without revisiting shared tails.
    for (auto& item : items) {
        if (item.order == missing) continue;
        u32 n = item.next;
        while (n != missing && items[n].order == missing) {
            items[n].order = item.order;
            items[n].fixed = item.fixed;
            n = items[n].next;
        }
    }
}
} // namespace

bool read_package(Archive& zip, Xml& xml, Report& report, Budget& budget, const Entry& e, Package& pkg) {
    if (e.size > 8 * MiB) limit("Package document exceeds 8 MiB.", e.path);
    pkg.path = e.path;
    // Use the same spelling as the rootfile and resolved local references.
    normalize_path(pkg.path);
    PackageReader visitor(report, pkg, budget);
    return xml.parse(zip, e, visitor) && !visitor.unknown_version;
}
} // namespace lint
