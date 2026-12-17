#pragma once
#include "archive.hpp"
#include <expat.h>
#include <exception>

namespace lint {
constexpr View ns_container = "urn:oasis:names:tc:opendocument:xmlns:container";
constexpr View ns_opf = "http://www.idpf.org/2007/opf";
constexpr View ns_dc = "http://purl.org/dc/elements/1.1/";
constexpr View ns_html = "http://www.w3.org/1999/xhtml";
constexpr View ns_svg = "http://www.w3.org/2000/svg";
constexpr View ns_math = "http://www.w3.org/1998/Math/MathML";
constexpr View ns_epub = "http://www.idpf.org/2007/ops";
constexpr View ns_ncx = "http://www.daisy.org/z3986/2005/ncx/";
constexpr View ns_smil = "http://www.w3.org/ns/SMIL";
constexpr View ns_xml = "http://www.w3.org/XML/1998/namespace";
constexpr View ns_xlink = "http://www.w3.org/1999/xlink";
constexpr View ns_enc = "http://www.w3.org/2001/04/xmlenc#";

struct QName {
    View uri, local;

    explicit QName(View full) {
        auto i = full.find('\x1f');
        if (i == View::npos)
            local = full;
        else {
            uri = full.substr(0, i);
            local = full.substr(i + 1);
        }
    }

    bool is(View ns, View tag) const { return local == tag && uri == ns; }
};

struct Attrs {
    const char** data;

    View get(View key, View ns = {}) const {
        for (auto a = data; *a; a += 2) {
            if (ns.empty()) {
                if (key == *a) return a[1];
            } else if (QName(*a).is(ns, key))
                return a[1];
        }
        return {};
    }

    bool contains(View key, View ns = {}) const { return get(key, ns).data() != nullptr; }
};

struct Visitor : Context {
    XML_Parser parser = nullptr;
    View media;
    bool v3;
    size_t depth = 0;

    Visitor(Context c, View type, bool epub3) : Context(c), media(type), v3(epub3) {}

    virtual ~Visitor() = default;
    virtual void open(QName name, Attrs attr) = 0;

    virtual void text(View) {}

    virtual void instruction(View, View) {}

    virtual void close(QName) {}

    virtual void finish() {}

    Pos pos() const {
#if XML_MAJOR_VERSION > 2 || XML_MINOR_VERSION >= 11
        return {u32(XML_GetCurrentLineNumber64(parser)), u32(XML_GetCurrentColumnNumber64(parser) + 1)};
#else
        return {u32(XML_GetCurrentLineNumber(parser)), u32(XML_GetCurrentColumnNumber(parser) + 1)};
#endif
    }

    void syntax(View message) const { err("RSC-005", message, pos()); }

    // Core elements have small fixed sets of unqualified attributes. Prefixed
    // attributes (e.g. xml:lang and rendition selectors) are handled separately.
    template <class... Keys> void unprefixed(Attrs a, View element, Keys... allowed) const {
        for (auto item = a.data; *item; item += 2) {
            QName key(*item);
            if (key.uri.empty() && !one_of(key.local, allowed...))
                syntax("Unexpected attribute " + quote(key.local) + " on " + quote(element) + ".");
        }
    }

    View required(Attrs a, View key, View ns = {}) const {
        auto v = a.get(key, ns);
        if (trim(v).empty()) syntax("Expected a non-empty " + quote(key) + " attribute.");
        return v;
    }
};

class Xml {
    XML_Parser parser_ = nullptr;

  public:
    Xml() = default;
    Xml(const Xml&) = delete;
    Xml& operator=(const Xml&) = delete;
    ~Xml();
    bool parse(Archive& archive, const Entry& entry, Visitor& visitor, std::optional<View> loaded = {});
};
} // namespace lint
