#include "book.hpp"

namespace lint {
namespace {
struct Control final : Visitor {
    Container& ocf;
    Map<Pos> ids;
    bool obfuscated = false, encrypted_data = false, rootfiles = false, wrong_root = false;
    u32 groups = 0;
    View root;

    Control(Context c, Container& data, View name)
        : Visitor(c, "application/xml", true), ocf(data), root(name) {}

    void open(QName name, Attrs a) override {
        if (depth == 1) {
            if (!name.is(ns_container, root)) {
                syntax("Expected the OCF " + quote(root) + " root element.");
                wrong_root = true;
                return;
            }
            if (root == "container") {
                unprefixed(a, root, "version");
                if (a.get("version") != "1.0") syntax("Expected container version 1.0.");
            }
            return;
        }
        // Never take package paths or encryption instructions from the wrong root.
        // Expat still checks the rest of the document for well-formedness.
        if (wrong_root) return;
        if (root == "container") {
            if (depth == 2) {
                rootfiles = name.is(ns_container, "rootfiles");
                if (rootfiles) {
                    if (++groups != 1) syntax("Only one rootfiles element is permitted.");
                } else if (!name.is(ns_container, "links"))
                    syntax("Unexpected child of container.");
            }
            if (depth > 3 || (depth == 3 && !name.is(ns_container, rootfiles ? "rootfile" : "link"))) {
                syntax("Unexpected child of the container structure.");
                return;
            }
            if (depth == 3 && name.is(ns_container, "link") && a.get("rel") == "mapping") {
                if (!ocf.mapping.empty() || a.get("media-type") != xhtml)
                    syntax("Only one XHTML rendition mapping document is allowed.");
                auto href = resolve(*this, pos(), {}, required(a, "href"));
                if (href.local() && !href.path.empty())
                    ocf.mapping = std::move(href.path);
                else {
                    ocf.incomplete = true;
                    err("RSC-006", "Rendition mapping must be a local file.", pos());
                }
            }
            if (depth == 3 && name.is(ns_container, "rootfile")) {
                unprefixed(a, "rootfile", "full-path", "media-type");
                bool selection = false;
                for (auto pair = a.data; *pair; pair += 2) {
                    QName k(*pair);
                    if (k.uri != "http://www.idpf.org/2013/rendition") continue;
                    if (one_of(k.local, "layout", "language", "media", "accessMode"))
                        selection = true;
                    else if (k.local != "label")
                        syntax("Unknown rendition selection attribute.");
                    if (k.local == "media") {
                        auto q = trim(pair[1]);
                        bool balanced =
                            std::count(q.begin(), q.end(), '(') == std::count(q.begin(), q.end(), ')');
                        if (!balanced ||
                            (q.find('(') == View::npos && !one_of(q, "screen", "print", "all", "speech")))
                            syntax("Invalid rendition media query.");
                    }
                }
                auto media = required(a, "media-type");
                auto value = a.get("full-path");
                if (!value.data()) {
                    ocf.missing_package = ocf.incomplete = true;
                    err("OPF-016", "Rootfile is missing full-path.", pos());
                    return;
                }
                if (trim(value).empty()) {
                    ocf.missing_package = ocf.incomplete = true;
                    err("OPF-017", "The package path cannot be empty.", pos());
                    return;
                }
                if (ocf.roots.size() >= 16 || value.size() > max_token)
                    limit("Too many or oversized rootfiles.");
                if (value.starts_with('/') || value.find("../") != View::npos ||
                    value.find('\\') != View::npos) {
                    ocf.missing_package = ocf.incomplete = true;
                    err("RSC-026", "Invalid package path.", pos());
                } else if (trim(media).empty()) {
                    ocf.missing_package = ocf.incomplete = true;
                } else if (media != opf) {
                    // EPUB 2 OCF can also describe a non-EPUB alternative.
                    // Decide once the package version is known.
                    if (!ocf.alternate) ocf.alternate = pos();
                } else if (std::find(ocf.roots.begin(), ocf.roots.end(), value) != ocf.roots.end())
                    syntax("Duplicate package reference.");
                else {
                    if (!ocf.roots.empty() && !selection) ocf.unqualified.push_back(pos());
                    ocf.roots.emplace_back(value);
                    normalize_path(ocf.roots.back());
                }
            }
            return;
        }
        if (auto id = a.get("Id"); !id.empty()) {
            auto [found, added] = ids.emplace(id, pos());
            if (!added) {
                if (found->second.line) {
                    err("RSC-005", "XML Id " + quote(id) + " is used more than once.", found->second);
                    found->second = {};
                }
                syntax("Duplicate XML Id " + quote(id) + ".");
            }
        }
        if (root == "encryption") {
            if (depth == 2 && (name.uri != ns_enc || !one_of(name.local, "EncryptedData", "EncryptedKey")))
                syntax("Unexpected encryption child.");
            if (depth == 2) {
                encrypted_data = name.is(ns_enc, "EncryptedData");
                obfuscated = false;
            }
            if (name.is(ns_enc, "EncryptionMethod"))
                obfuscated = one_of(required(a, "Algorithm"), "http://www.idpf.org/2008/embedding",
                                    "http://ns.adobe.com/pdf/enc#RC");
            if (encrypted_data && name.is(ns_enc, "CipherReference")) {
                auto target = resolve(*this, pos(), {}, required(a, "URI"));
                if (target.local()) (obfuscated ? ocf.obfuscated : ocf.encrypted).insert(target.path);
            }
            if (name.local == "Compression") {
                if (!one_of(a.get("Method"), "0", "8")) syntax("Unsupported compression method.");
                auto n = required(a, "OriginalLength");
                if (!std::all_of(n.begin(), n.end(), digit)) syntax("Expected a numeric OriginalLength.");
            }
        } else if (root == "signatures" && depth == 2 &&
                   !name.is("http://www.w3.org/2000/09/xmldsig#", "Signature"))
            syntax("Expected an XML signature.");
    }

    void finish() override {
        if (!wrong_root && root == "container" && ocf.roots.empty())
            err("RSC-003", "No EPUB package is declared in container.xml.");
    }
};

struct SharedMetadata final : Visitor {
    Container& ocf;
    bool mapping, version = false, resource_map = false, identified = false, modified = false;
    bool wrong_root = false;
    std::string uid;
    static constexpr View type_name = "edupub";
    size_t matched = 0;
    bool in_type = false;

    SharedMetadata(Context c, Container& shared, bool map)
        : Visitor(c, map ? xhtml : "application/xml"sv, true), ocf(shared), mapping(map) {}

    void open(QName n, Attrs a) override {
        if (depth == 1) {
            wrong_root =
                mapping ? !n.is(ns_html, "html") : !n.is("http://www.idpf.org/2013/metadata", "metadata");
            if (wrong_root)
                syntax(mapping ? "Rendition mappings must be XHTML." : "Invalid shared metadata root.");
        }
        if (wrong_root) return;
        if (mapping) {
            if (n.is(ns_html, "meta") && a.get("name") == "epub.multiple.renditions.version")
                version = a.get("content") == "1.0";
            if (n.is(ns_html, "nav")) {
                auto type = required(a, "type", ns_epub);
                resource_map |= has(type, "resource-map");
            }
            return;
        }
        if (depth == 1) uid = required(a, "unique-identifier");
        in_type = n.is(ns_dc, "type");
        matched = 0;
        if (n.is(ns_dc, "identifier") && a.get("id") == uid) identified = true;
        if (n.local == "meta" && a.get("property") == "dcterms:modified") modified = true;
    }

    void text(View s) override {
        // Expat may split a value anywhere, including in leading whitespace.
        // Only the trimmed value "edupub" is relevant here.
        if (!in_type) return;
        for (auto ch : s) {
            if (space(ch) && (matched == 0 || matched == type_name.size())) continue;
            if (matched == type_name.size() || type_name[matched] != ch) {
                in_type = false;
                return;
            }
            ++matched;
        }
    }

    void close(QName n) override {
        if (in_type && n.is(ns_dc, "type") && matched == type_name.size()) ocf.edupub = true;
        in_type = false;
    }

    void finish() override {
        if (wrong_root) return;
        if (mapping && (!version || !resource_map))
            syntax("Expected rendition version 1.0 and a resource-map nav.");
        if (!mapping && (!identified || !modified))
            syntax("Shared metadata requires an identifier and modification date.");
    }
};
} // namespace

Container read_container(Archive& archive, Xml& xml, Log& log) {
    Container ocf;
    auto read = [&](View path, View name) {
        if (auto entry = archive.find(path)) {
            if (entry->size > 4 * MiB) limit("OCF control file exceeds 4 MiB.", path);
            Control control({log, path}, ocf, name);
            const bool parsed = xml.parse(archive, *entry, control) && !control.wrong_root;
            if (!parsed) ocf.incomplete = true;
            if (!parsed && name == "container") {
                // A partially parsed rootfile list cannot select a rendition.
                ocf.roots.clear();
                ocf.mapping.clear();
            }
        } else if (name == "container")
            Context{log, path}.fatal("RSC-002", "Missing META-INF/container.xml.");
    };
    read(container_path, "container");
    read("META-INF/encryption.xml", "encryption");
    read("META-INF/signatures.xml", "signatures");
    if (ocf.roots.size() > 1 || !ocf.mapping.empty()) {
        auto metadata = [&](View path, bool map) {
            if (auto e = archive.find(path)) {
                SharedMetadata doc({log, path}, ocf, map);
                if (!xml.parse(archive, *e, doc) || doc.wrong_root)
                    ocf.incomplete = true;
                else if (!map)
                    ocf.metadata = true;
            } else if (map) {
                ocf.incomplete = true;
                Context{log, path}.err("RSC-007", "Missing mapping document.");
            }
        };
        if (ocf.roots.size() > 1) metadata("META-INF/metadata.xml", false);
        if (!ocf.mapping.empty()) metadata(ocf.mapping, true);
    }
    // A hash table's iteration order differs between standard libraries.
    // Sort only missing names so the diagnostic sample is reproducible.
    std::vector<View> missing_files;
    for (const auto* resources : {&ocf.encrypted, &ocf.obfuscated})
        for (const auto& target : *resources)
            if (!archive.find(target)) missing_files.push_back(target);
    std::sort(missing_files.begin(), missing_files.end());
    for (const auto target : missing_files)
        Context{log, "META-INF/encryption.xml"}.err("RSC-007",
                                                    "Missing encrypted resource " + quote(target) + ".");
    return ocf;
}
} // namespace lint
