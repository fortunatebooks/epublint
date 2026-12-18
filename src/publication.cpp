#include "book.hpp"
#include <cstring>

namespace lint {
namespace {
void check_binary(Context c, View type, View s, size_t size) {
    View found;
    if (s.starts_with("\x89PNG\r\n\x1a\n"))
        found = "image/png";
    else if (s.starts_with("\xff\xd8\xff"))
        found = "image/jpeg";
    else if (s.starts_with("GIF87a") || s.starts_with("GIF89a"))
        found = "image/gif";
    else if (s.starts_with("RIFF") && s.size() >= 12 && s.substr(8, 4) == "WEBP")
        found = "image/webp";
    if (one_of(type, "image/jpeg", "image/png", "image/gif", "image/webp")) {
        if (found.empty() || (found == "image/png" && (size < 33 || s.substr(12, 4) != "IHDR")) ||
            (found == "image/jpeg" && size < 12) || (found == "image/gif" && size < 13) ||
            (found == "image/webp" && size < 20)) {
            c.err("MED-004", "Missing or damaged image header.");
            c.err("PKG-021", "Image data is not readable.");
            return;
        }
        if (type != found)
            c.err("OPF-029", "Image header indicates " + quote(found) + " instead of " + quote(type) + ".");
        auto dot = c.path.rfind('.');
        auto ext = dot == View::npos ? "" : lowercase(c.path.substr(dot + 1));
        if ((found == "image/jpeg" && !one_of(ext, "jpg", "jpeg", "jpe", "jfif")) ||
            (found != "image/jpeg" && ext != found.substr(6)))
            c.warn("PKG-022", "The file extension does not match the image header.");
    } else if (font_type(type)) {
        if (!s.starts_with("\0\1\0\0"sv) && !s.starts_with("OTTO") && !s.starts_with("ttcf") &&
            !s.starts_with("wOFF") && !s.starts_with("wOF2") && !s.starts_with("true") &&
            !s.starts_with("typ1"))
            c.warn("LINT-101", "Unrecognized font header. Check the file and obfuscation metadata.");
    } else if (type == "audio/mpeg" && !s.starts_with("ID3") &&
               !(s.size() > 1 && (s[0] & 255) == 255 && (s[1] & 224) == 224))
        c.warn("LINT-102", "Expected an ID3 header or MPEG frame.");
    else if ((type == "audio/mp4" || type == "video/mp4") && (s.size() < 12 || s.substr(4, 4) != "ftyp"))
        c.warn("LINT-102", "Expected an MP4 file type box.");
    else if (type == "audio/ogg" && !s.starts_with("OggS"))
        c.warn("LINT-102", "Missing Ogg header.");
}

bool xml_type(View t) {
    return t.ends_with("+xml") || t == "text/xml" || t == "application/xml";
}

void viewport(Context c, const Summary& d) {
    if (!d.viewports) {
        c.err("HTM-046", "Fixed-layout XHTML needs viewport metadata.");
        return;
    }
    auto s = trim(d.viewport);
    auto at = d.viewport_pos;
    bool width = false, height = false;
    while (!s.empty()) {
        auto end = s.find_first_of(",;");
        auto field = trim(s.substr(0, end));
        if (end == View::npos)
            s = {};
        else
            s = trim(s.substr(end + 1));
        if (field.empty()) continue;
        auto eq = field.find('=');
        if (eq == View::npos || !eq) {
            if (field == "width" || field == "height") {
                c.err("HTM_057", "Empty viewport dimension.", at);
                if (field == "width")
                    width = true;
                else
                    height = true;
            }
            continue;
        }
        auto name = trim(field.substr(0, eq)), value = trim(field.substr(eq + 1));
        if (name != "width" && name != "height") continue;
        auto& seen = name == "width" ? width : height;
        if (seen) c.err("HTM_059", "Repeated viewport dimension " + quote(name) + ".", at);
        seen = true;
        if ((name == "width" && value == "device-width") || (name == "height" && value == "device-height"))
            continue;
        if (value.empty() && field.ends_with('=')) {
            c.err("HTM-047", "Incomplete viewport dimension.", at);
            continue;
        }
        bool good = true, dot = false, nonzero = false;
        for (char x : value) {
            if (x == '.' && !dot) {
                dot = true;
                continue;
            }
            if (!digit(x)) good = false;
            nonzero |= x != '0';
        }
        if (!good || !nonzero) c.err("HTM_057", "Invalid viewport " + std::string(name) + ".", at);
    }
    if (!width) c.err("HTM_056", "The viewport is missing a width.", at);
    if (!height) c.err("HTM_056", "The viewport is missing a height.", at);
}

struct Publication {
    Archive& zip;
    Report& report;
    Xml xml;
    Budget budget;
    Container ocf;
    // Entry addresses are stable after indexing. A ZIP member may spell its
    // name differently from the normalized reference that led us to it.
    std::unordered_set<const Entry*> seen;
    Cache* previous;
    Cache next;
    size_t work = 0, suggestion_budget = 65536;

    Publication(Archive& z, Report& r, Cache* cache) : zip(z), report(r), previous(cache) {}

    void analyze(const Item& item, bool v3, Summary& doc, std::optional<View> packed, View prefix) {
        auto& entry = *item.entry;
        Context c{doc, item.path};
        if (item.type == css) {
            if (entry.size > 8 * MiB) limit("Stylesheet exceeds 8 MiB.");
            std::string combined;
            zip.consume(
                entry,
                [&](View chunk) {
                    if (chunk.size() == entry.size)
                        check_stylesheet(doc, item.path, chunk);
                    else
                        combined += chunk;
                },
                packed);
            if (!combined.empty()) check_stylesheet(doc, item.path, combined);
        } else if (xml_type(item.type)) {
            read_content(zip, xml, item, v3, doc, packed);
        } else if (zip.unpacked()) {
            if (!ocf.obfuscated.contains(item.path))
                check_binary(c, item.type, zip.loose_header(entry), entry.size);
        } else if (!prefix.empty()) {
            check_binary(c, item.type, prefix, entry.size);
        } else {
            std::string header;
            zip.consume(
                entry,
                [&](View chunk) {
                    if (header.empty()) header = chunk.substr(0, 64);
                },
                packed);
            if (!ocf.obfuscated.contains(item.path)) check_binary(c, item.type, header, entry.size);
        }
    }

    std::shared_ptr<const Summary> summary(const Item& item, bool v3, View prefix) {
        const auto& e = *item.entry;
        auto nav = item.properties & (Nav | DataNav);
        // Byte identity is stronger than a ZIP CRC or modification time. The
        // cache contains only local facts. Package and graph rules run afresh.
        bool eligible = previous && e.packed <= 512 * KiB && !ocf.obfuscated.contains(item.path) &&
                        (!zip.unpacked() || item.type == css || xml_type(item.type));
        std::optional<View> packed;
        if (eligible) {
            packed = zip.packed(e);
            auto it = previous->resources.find(item.path);
            if (it != previous->resources.end()) {
                auto& old = it->second;
                if (old.summary && old.unpacked == zip.unpacked() &&
                    old.summary->accessibility == (report.accessibility && content_type(item.type)) &&
                    old.v3 == v3 && old.navigation == nav && old.type == item.type &&
                    old.method == e.method && old.size == e.size && old.crc == e.crc &&
                    budget.fits(old.summary->cost) && old.packed == *packed) {
                    auto result = old.summary;
                    ++report.cache_hits;
                    retain(item, std::move(old));
                    return result;
                }
            }
        }
        auto doc = std::make_shared<Summary>();
        // Apply the remaining book budget while parsing, not after allocating
        // another chapter's worth of storage. If a cached chapter no longer
        // fits, parse it again to report the same location as a fresh check.
        doc->cost = budget;
        doc->v3 = v3;
        doc->accessibility = report.accessibility && content_type(item.type);
        try {
            analyze(item, v3, *doc, packed, prefix);
        } catch (Stop& stop) {
            // A limit or an integrity error can follow useful local findings.
            // Report them once and never cache a partially read document.
            stop.locate(item.path);
            report.take_issues(*doc);
            throw;
        }
        doc->cost.records -= budget.records;
        doc->cost.bytes -= budget.bytes;
        if (!doc->issues.empty())
            report.take_issues(*doc);
        else if (eligible)
            retain(item, {std::string(*packed), item.type, e.size, e.crc, e.method, v3, nav, zip.unpacked(),
                          doc});
        return doc;
    }

    void retain(const Item& item, Cached&& resource) {
        auto cost = resource.summary->cost;
        size_t charge = resource.packed.size() + item.path.size() + item.type.size() + cost.bytes +
                        cost.records * 128 + 512;
        if (charge > 16 * MiB - next.bytes) return;
        if (next.resources.emplace(item.path, std::move(resource)).second) next.bytes += charge;
    }

#ifdef EPUBLINT_WINDOWED_INFLATE
    // Scans only collect bytes and verify integrity. All diagnostics, including
    // any decompression failures, are still issued in original manifest order.
    std::vector<BinaryScan> prepare(Package& book, size_t& first) {
        std::vector<BinaryScan> scans;
        if (zip.expanded_size() < 4 * MiB || ocf.roots.size() != 1) return scans;
        for (const auto& item : book.items) {
            if (item.remote || item.type == css || xml_type(item.type)) continue;
            auto e = zip.find(item.path);
            if (!e || e->method != 8 || e->size < 64 * KiB || (previous && e->packed <= 512 * KiB) ||
                item.path == book.path || item.path.starts_with("META-INF/") || item.path == "mimetype" ||
                book.find(item.path) != &item || ocf.obfuscated.contains(item.path) ||
                ocf.encrypted.contains(item.path))
                continue;
            if (scans.empty()) first = size_t(&item - book.items.data());
            scans.push_back({e});
        }
        return scans;
    }
#endif

    void process_items(Package& book, std::span<Item> items, std::span<const BinaryScan> scans = {}) {
        Context pkg{report, book.path};
        size_t next_scan = 0;
        for (auto& item : items) {
            auto& checks = report.coverage;
            const auto kind = item.type == css      ? Check::stylesheets
                              : xml_type(item.type) ? Check::documents
                                                    : Check::media;
            auto unavailable = [&] {
                checks.start(kind);
                checks.interrupt(kind);
                if (content_type(item.type)) checks.interrupt(Check::accessibility);
            };
            if (item.remote && item.path.empty()) {
                unavailable(); // URL error already reported
                continue;
            }
            if (item.remote) {
                ++checks.remote;
                if (item.order != missing || !book.v3 || item.type == xhtml)
                    pkg.err("RSC-006", "Spine and EPUB 2 resources must be local.", item.pos);
                continue;
            }
            item.entry = zip.find(item.path);
            if (!item.entry || item.entry->directory()) {
                unavailable();
                pkg.err("RSC-001", "Missing manifest resource " + quote(item.path) + ".", item.pos);
                continue;
            }
            if (item.path == book.path || item.path.starts_with("META-INF/") || item.path == "mimetype") {
                unavailable();
                continue;
            }
            if (const auto* first = book.find(item.path); first != &item) {
                // OPF-074 was already reported. One parse cannot cover two
                // incompatible resource types or navigation contexts.
                if (!first || first->type != item.type ||
                    ((first->properties ^ item.properties) & (Nav | DataNav)))
                    unavailable();
                continue;
            }
            seen.emplace(item.entry);
            if ((work += item.entry->size) > 2048ULL * MiB)
                limit("Renditions exceed the processing budget.", item.path);
            if (ocf.obfuscated.contains(item.path) &&
                !one_of(item.type, "font/ttf", "font/otf", "font/woff", "font/woff2", "font/collection",
                        "application/font-sfnt", "application/font-woff", "application/vnd.ms-opentype")) {
                unavailable();
                pkg.err("PKG-026", "Obfuscation requires a core font media type.", item.pos);
                if (!zip.unpacked()) zip.consume(*item.entry, [](View) {});
                continue;
            }
            if (ocf.encrypted.contains(item.path)) {
                unavailable();
                pkg.warn("RSC-004", "Encrypted resource could not be examined.", item.pos);
                if (!zip.unpacked()) zip.consume(*item.entry, [](View) {});
                continue;
            }
            View prefix;
            if (next_scan < scans.size() && scans[next_scan].entry == item.entry) {
                const auto& scan = scans[next_scan++];
                if (scan.verified)
                    prefix = View(reinterpret_cast<const char*>(scan.prefix.data()), scan.prefix.size());
            }
            // Standard font obfuscation excludes only the signature check.
            // The compressed bytes are still verified for archived input.
            if (ocf.obfuscated.contains(item.path))
                ++checks.obfuscated;
            else
                checks.start(kind);
            item.doc = summary(item, book.v3, prefix);
            if (!item.doc->parsed || item.doc->decoding_failed) unavailable();
            auto cost = item.doc->cost;
            budget.charge(cost.bytes, cost.records);
        }
    }

    void process(Package& book) {
#ifdef EPUBLINT_WINDOWED_INFLATE
        size_t first = 0;
        auto scans = prepare(book, first);
        auto items = std::span(book.items);
        if (!scans.empty()) {
            zip.scan_binaries(scans, [&] { process_items(book, items.first(first)); });
        }
        process_items(book, items.subspan(first), scans);
#else
        process_items(book, book.items);
#endif
        report.coverage.start(Check::references);
        Context pkg{report, book.path};
        if (report.dependencies) {
            for (const auto& item : book.items)
                if (!item.remote) report.link(book.path, item.path);
        }
        for (const auto& link : book.links) {
            report.link(book.path, link.path);
            auto target = book.find(link.path);
            if (link.guide) {
                if (!target)
                    pkg.err("OPF-031", "Unknown guide target " + quote(link.path) + ".", link.pos);
                else if (!content_type(target->type))
                    pkg.err("OPF-032", "The guide must link to content documents.", link.pos);
                if (!zip.find(link.path))
                    pkg.err("RSC-007", "Missing guide resource " + quote(link.path) + ".", link.pos);
            } else {
                if (target && !target->in_spine && !link.embedded)
                    pkg.err("OPF-067", "Resource is both a metadata link and a manifest item.", link.pos);
                if (!zip.find(link.path))
                    pkg.warn("RSC-007w", "Linked metadata resource is missing.", link.pos);
            }
        }
        graph(book);
    }

    void graph(Package& book);

    void run() {
        auto& checks = report.coverage;
        checks.start(Check::container);
        ocf = read_container(zip, xml, report);
        if (ocf.incomplete || ocf.roots.empty()) checks.interrupt(Check::container);
        checks.finish(Check::container);
        // Shared metadata was consumed even when the XML parser stopped early.
        if (ocf.roots.size() > 1)
            if (auto* entry = zip.find("META-INF/metadata.xml")) seen.insert(entry);
        if (!ocf.mapping.empty()) {
            seen.emplace(zip.find(ocf.mapping));
            report.link(container_path, ocf.mapping);
        }
        bool any = false, missing_shared_type = false;
        for (const auto& root : ocf.roots) {
            checks.start(Check::package);
            if (ocf.missing_package) checks.interrupt(Check::package);
            report.link(container_path, root);
            auto entry = zip.find(root);
            if (!entry) {
                checks.interrupt(Check::package);
                Context{report, root}.fatal("OPF-002", "Missing package document.");
                continue;
            }
            seen.insert(entry);
            Package book;
            if (!read_package(zip, xml, report, budget, *entry, book)) {
                checks.interrupt(Check::package);
                continue;
            }
            if (book.v3 && ocf.alternate) {
                Context{report, container_path}.err(
                    "RSC-005", "EPUB 3 rootfiles require media-type application/oebps-package+xml.",
                    *ocf.alternate);
                checks.interrupt(Check::container);
                checks.interrupt(Check::package);
                ocf.alternate.reset();
            }
            if (&root == &ocf.roots.back()) checks.finish(Check::package);
            if (!any && ocf.roots.size() > 1) {
                Context c{report, container_path};
                if (!book.v3)
                    c.err("PKG-013", "EPUB 2 only supports one rendition.");
                else {
                    if (!zip.find("META-INF/metadata.xml"))
                        c.warn("RSC-019", "Multiple renditions need shared metadata.");
                    for (auto p : ocf.unqualified)
                        c.warn("RSC-017", "Provide selection criteria for additional renditions.", p);
                }
            }
            if (ocf.metadata && book.edupub && !ocf.edupub && !missing_shared_type) {
                Context{report, "META-INF/metadata.xml"}.err(
                    "RSC-005", "Shared metadata is missing the EDUPUB type declared by a rendition.");
                missing_shared_type = true;
            }
            if (ocf.metadata && ocf.edupub && !book.edupub)
                Context{report, root}.err(
                    "RSC-005", "This rendition is missing the EDUPUB type declared in shared metadata.");
            any = true;
            process(book);
        }
        checks.finish_book();
        if (!zip.unpacked())
            for (const auto& e : zip.entries()) {
                if (seen.contains(&e) || one_of(e.path, "mimetype", container_path,
                                                "META-INF/encryption.xml", "META-INF/signatures.xml"))
                    continue;
                zip.consume(e, [](View) {});
            }
        checks.finish(Check::archive);
        if (report.excerpts) add_excerpts(zip, report, ocf);
        if (previous) *previous = std::move(next);
    }
};

bool hyperlink(Role role) {
    return role == Role::link || role == Role::nav || role == Role::ncx_link || role == Role::page ||
           role == Role::landmark;
}

bool allowed_remote(Role role, View type) {
    return role == Role::media || role == Role::video || role == Role::video_source ||
           role == Role::audio_source || role == Role::overlay_audio || role == Role::font ||
           (role == Role::object && (type.starts_with("audio/") || type.starts_with("video/")));
}

void features(Context c, const Item& item, u32 actual) {
    constexpr std::pair<u32, View> names[] = {{InlineSvg, "svg"},
                                              {Script, "scripted"},
                                              {Math, "mathml"},
                                              {Switch, "switch"},
                                              {Remote, "remote-resources"}};
    for (auto [bit, label] : names) {
        if ((actual & bit) == (item.properties & bit)) continue;
        if (actual & bit)
            c.err("OPF-014", "Declare " + quote(label) + " on this manifest item.", item.pos);
        else if (bit == Remote) {
            if (!(actual & Script)) c.warn("OPF-018", "No remote resources found for this item.", item.pos);
        } else
            c.err("OPF-015", "Remove the unused " + quote(label) + " property.", item.pos);
    }
}

void Publication::graph(Package& book) {
    Context pkg{report, book.path};
    bool scripted = false, dictionary = false, pages = false, breaks = false, index_content = false,
         microdata = false, rdfa = false;
    bool active = book.active_class.empty(), playback = book.playback_class.empty();
    Map<std::string> tips;
    Map<std::string> overlays;
    for (auto& item : book.items) {
        if (!item.doc || !item.doc->parsed) continue;
        const auto& doc = *item.doc;
        Context c{report, item.path};
        active |= doc.classes.contains(book.active_class);
        playback |= doc.classes.contains(book.playback_class);
        pages |= doc.page_lists > 0;
        breaks |= doc.page_break;
        dictionary |= doc.dictionary;
        index_content |= doc.index;
        microdata |= doc.microdata;
        rdfa |= doc.rdfa;
        if (doc.region && !(item.properties & DataNav))
            c.err("HTM-052", "Region navigation must be in a data navigation document.");
        if (item.properties & Index && !doc.index) {
            pkg.err("OPF-015", "No index in the declared index document.", item.pos);
            c.err("RSC-005", "Expected index semantics.");
        }
        if ((book.index || (item.properties & Index)) && doc.index && !doc.index_entries)
            c.err("RSC-005", "An index needs an entry list.");
        scripted |= (doc.features & Script) != 0;
        if (item.type == ncx && !doc.ncx_uid.empty() && !book.uid.empty() && doc.ncx_uid != book.uid)
            c.err("NCX-001", "NCX dtb:uid does not match the package identifier.");
        if (item.fixed) {
            if (item.type == xhtml) viewport(c, doc);
            if (item.type == svg && !doc.viewbox)
                c.err("HTM-048", "Fixed-layout SVG needs a viewBox or absolute dimensions.");
        }
        u32 actual = doc.features;
        Target base;
        if (!doc.base.empty()) base = resolve(c, {}, item.path, doc.base, book.v3);
        auto resolve_ref = [&](const Ref& r) {
            // Earlier head links were encountered before the base declaration.
            bool use_base = !doc.base.empty() && size_t(&r - doc.refs.data()) >= doc.base_from;
            View origin = use_base ? View(base.path) : View(item.path);
            return resolve(c, r.pos, origin, doc.url_of(r), book.v3,
                           use_base && base.scheme == Scheme::remote);
        };
        std::array<std::pair<u32, u32>, 2> last{};
        std::unordered_set<u32> audio_groups;
        for (const auto& ref : doc.refs)
            if (ref.role == Role::audio_source) {
                auto dest = resolve_ref(ref);
                auto resource = book.find(dest.path);
                if (resource && (resource->supported || resource->fallback_core))
                    audio_groups.insert(ref.group);
            }
        for (const auto& r : doc.refs) {
            const auto hint = doc.type_of(r);
            const auto raw = doc.url_of(r);
            // Forward references can now use the completed ID index.
            if (doc.known_local(raw, r.role, item.type, hint)) continue;
            auto target = resolve_ref(r);
            if (target.scheme == Scheme::invalid) {
                // An invalid resource URL makes an unused remote-resources
                // warning unreliable. Keep the URL error at its source.
                if (!hyperlink(r.role)) actual |= item.properties & Remote;
                continue;
            }
            const auto role = r.role;
            if (report.dependencies && target.local()) report.link(item.path, target.path);
            if (role == Role::metadata) continue;
            bool link = hyperlink(role);
            if (target.scheme == Scheme::data) {
                View type = View(target.path).substr(5);
                if (link)
                    c.err("RSC-029", "Data URLs are not allowed as document links.", r.pos);
                else if (role == Role::image && !supported_media(type))
                    c.err("RSC-032", "Missing fallback for data URL.", r.pos);
                continue;
            }
            if (target.path == book.path && target.fragment.starts_with("epubcfi(")) continue;
            auto dest = book.find(target.path);
            if (!target.local()) {
                if (link) {
                    if (dest) c.err("RSC-006", "A manifested hyperlink target must be local.", r.pos);
                    if (role == Role::nav || role == Role::page || role == Role::landmark)
                        c.err("NAV-010", "Navigation links must be local.", r.pos);
                    else {
                        auto scheme = View(target.path).substr(0, target.path.find(':'));
                        if (!target.path.starts_with("//") &&
                            !one_of(lowercase(scheme), "http", "https", "ftp", "mailto", "tel", "sms",
                                    "urn", "geo", "news", "irc", "ircs", "doi", "data", "javascript",
                                    "sftp", "ftps", "facetime", "webcal"))
                            c.warn("HTM-025", "Unrecognized hyperlink scheme " + quote(scheme) + ".",
                                   r.pos);
                    }
                    continue;
                }
                if (!book.v3 || !allowed_remote(role, dest ? View(dest->type) : hint)) {
                    c.err("RSC-006", "This resource must be inside the EPUB: " + quote(raw) + ".", r.pos);
                    if (item.properties & Remote) actual |= Remote;
                    continue;
                }
                actual |= Remote;
                if (target.path.starts_with("http:"))
                    c.warn("RSC-031", "Use HTTPS for remote resources.", r.pos);
            }
            if (!dest) {
                if (target.local() && !zip.find(target.path)) {
                    auto issue =
                        c.err("RSC-007", "Cannot find " + quote(target.path) + " in the EPUB.", r.pos);
                    if (issue && target.path.size() <= 1024) {
                        issue->target = target.path;
                        suggest(*issue, book, nullptr, tips, suggestion_budget);
                    }
                } else
                    c.err("RSC-008", "Reference is not in the manifest: " + quote(target.path) + ".",
                          r.pos);
                continue;
            }
            auto mime = View(dest->type);
            // External SVG embeds may be declared. Only inline markup requires the property.
            if (mime == svg && (item.properties & InlineSvg) &&
                (role == Role::image || role == Role::object || role == Role::frame ||
                 role == Role::poster || role == Role::picture_image || role == Role::picture_source ||
                 role == Role::background))
                actual |= InlineSvg;
            if (role == Role::region && !dest->fixed)
                c.err("NAV-009", "Region navigation requires fixed layout.", r.pos);
            if (link || role == Role::search) {
                if (!content_type(mime) && !dest->fallback_content && mime != "text/html" &&
                    (book.v3 || mime != "application/x-dtbook+xml"))
                    c.err(role == Role::search ? "RSC-021" : "RSC-010",
                          "Link target is not a content document.", r.pos);
                else if (!book.spine.empty() && !dest->in_spine && dest != &item &&
                         !(dest->properties & Nav))
                    c.err("RSC-011", "Linked document is outside the spine: " + quote(target.path) + ".",
                          r.pos);
                if (dest != &item || role == Role::nav || role == Role::landmark || role == Role::page)
                    dest->linked = true;
            }
            if (!hint.empty() && trim(hint.substr(0, hint.find(';'))) != mime && role != Role::script)
                c.warn("OPF-013", "Referenced media type differs from the manifest.", r.pos);
            if (role == Role::script && !javascript(mime))
                c.err("RSC-034", "Scripts require JavaScript media types.", r.pos);
            if (role == Role::import && mime != css)
                c.err("RSC-010", "A CSS import must target another stylesheet.", r.pos);
            if (role == Role::image && mime != svg && target.has_hash)
                c.warn("RSC-009", "Fragment on a non-SVG image.", r.pos);
            if (role == Role::overlay_audio) {
                if (!dest->supported || !mime.starts_with("audio/"))
                    c.err("MED-005", "Unsupported overlay audio.", r.pos);
                if (target.has_hash) c.err("MED-014", "Overlay audio cannot use URL fragments.", r.pos);
            }
            if (role == Role::overlay_text) {
                auto [it, first] = overlays.emplace(dest->id, item.id);
                if (!first && it->second != item.id)
                    c.err("MED_011", "More than one overlay targets this document.", r.pos);
                else if (dest->overlay.empty())
                    c.err("MED_010", "The target has no media-overlay attribute.", r.pos);
                else if (dest->overlay != item.id)
                    c.err("MED_012", "Overlay and package references disagree.", r.pos);
            }
            if (role == Role::picture_image && !dest->supported)
                c.err("MED-003", "Use a core image type as picture fallback.", r.pos);
            if (role == Role::picture_source && !dest->supported && hint.empty())
                c.err("MED_007", "Declare the source type for a foreign picture resource.", r.pos);
            if (!dest->fallback_core && !r.fallback) {
                bool image = role == Role::image || role == Role::poster || role == Role::background;
                bool embedded = role == Role::object || role == Role::media || role == Role::frame ||
                                (role == Role::video && mime.starts_with("audio/")) ||
                                (role == Role::audio_source && !audio_groups.contains(r.group));
                if ((image && (!dest->supported || !mime.starts_with("image/"))) ||
                    (embedded && !dest->supported && !mime.starts_with("video/")))
                    c.err("RSC-032", "No usable fallback for " + quote(dest->path) + ".", r.pos);
            }
            u32 offset = 0;
            if (!target.fragment.empty() && dest->doc && dest->doc->parsed && xml_type(mime)) {
                View frag = target.fragment;
                bool cfi = frag.starts_with("epubcfi(");
                bool svg_view = (mime == svg && frag.starts_with("svgView(")) ||
                                frag.starts_with("xywh=") || frag.starts_with("xyn=");
                if (role == Role::overlay_text && (cfi || (!ncname(frag) && !svg_view))) {
                    c.warn(mime == svg ? "MED_018" : "MED_017", "Unsupported overlay fragment.", r.pos);
                } else if (!cfi && !svg_view && !frag.starts_with(":~:text=")) {
                    offset = dest->doc->ids.order(frag);
                    if (!offset) {
                        auto issue = c.err(
                            "RSC-012", "No ID " + quote(frag) + " in " + quote(target.path) + ".", r.pos);
                        if (issue && target.path.size() <= 1024 && frag.size() <= 512) {
                            issue->target = target.path;
                            issue->fragment = frag;
                            suggest(*issue, book, dest, tips, suggestion_budget);
                        }
                    }
                }
            }
            if (role == Role::nav && dest->order != missing) {
                auto& previous_target = last[role == Role::page];
                auto current = std::pair{dest->order, offset};
                if (current < previous_target)
                    c.warn("NAV-011", "Navigation targets are out of reading order.", r.pos);
                previous_target = current;
            }
        }
        if (book.v3) features(pkg, item, actual);
    }
    if (book.v3)
        for (const auto& item : book.items) {
            if (!item.linear && !item.linked && !scripted)
                pkg.err("OPF-096", "No link reaches the non-linear resource " + quote(item.path) + ".",
                        item.pos);
            if (!item.overlay.empty() && !overlays.contains(item.id)) {
                const auto* overlay = book.identifier(item.overlay);
                if (overlay && overlay->type == smil && overlay->doc && overlay->doc->parsed)
                    pkg.err("MED_013", "The designated overlay does not target this document.", item.pos);
            }
        }
    for (const auto& collection : book.collections) {
        bool has_dictionary = false;
        for (const auto& link : collection.links) {
            if (link.local) report.link(book.path, link.path);
            auto dest = book.find(link.path);
            if (!dest || !dest->doc || !dest->doc->parsed) continue;
            if (!link.fragment.empty() && xml_type(dest->type) && !link.fragment.starts_with("epubcfi(") &&
                !dest->doc->ids.contains(link.fragment))
                pkg.err("RSC-012", "Unknown collection fragment " + quote(link.fragment) + ".", link.pos);
            has_dictionary |= dest->doc->dictionary;
            if (collection.role == "index" && (!dest->doc->index || !dest->doc->index_entries))
                pkg.err("RSC-005", "An index collection must point to index content.", collection.pos);
        }
        if (collection.role == "dictionary" && !has_dictionary)
            pkg.err("OPF-078", "Dictionary collection lacks dictionary content.", collection.pos);
    }
    if (book.index && !index_content)
        pkg.err("RSC-005", "The publication declares an index but none was found.");
    if (book.edupub && microdata && !rdfa)
        pkg.warn("HTM-051", "EDUPUB recommends RDFa for semantic metadata.");
    if (book.edupub && pages && (book.source.empty() || !book.pagination_source))
        pkg.err("OPF-066", "Identify the pagination source for this page list.");
    if (book.dictionary && !dictionary) pkg.err("OPF-078", "No dictionary content found.");
    if (!book.dictionary && dictionary)
        pkg.warn("OPF-079", "Consider declaring the dictionary publication type.");
    if (book.edupub && breaks && !pages) pkg.err("NAV-003", "EDUPUB page breaks require a page list.");
    if (!active || !playback) pkg.err("CSS-030", "Overlay highlighting class is not defined in CSS.");
}
} // namespace

void validate(Input& source, Report& report, Cache* cache) {
    report.coverage.start(Check::archive);
    Archive zip(source, report);
    Publication publication(zip, report, cache);
    publication.run();
}
} // namespace lint
