#include "xml.hpp"
#include "entities.hpp"
#include <utf8proc.h>
#include <cstring>

namespace lint {
namespace {
View nullable(const char* p) {
    return p ? View(p) : View();
}

struct Callbacks {
    Visitor& doc;
    std::exception_ptr pending;
    Pos stopped_at{};
    bool abort = false;
    bool wide = false;
    size_t entities = 0;

    // No C++ exception may unwind through Expat. Finish consuming the entry for CRC.
    template <class F> static void invoke(void* opaque, F fn) noexcept {
        auto& state = *static_cast<Callbacks*>(opaque);
        if (state.abort) return;
        try {
            fn(state.doc);
        } catch (...) {
            // Expat can still visit the end of a self-closing element after
            // stopping. Keep the original event's location.
            state.stopped_at = state.doc.pos();
            state.pending = std::current_exception();
            state.abort = true;
            XML_StopParser(state.doc.parser, XML_FALSE);
        }
    }

    static void XMLCALL start(void* p, const char* element, const char** attrs) {
        invoke(p, [&](Visitor& doc) {
            if (++doc.depth > 256) limit("XML nesting exceeds 256 elements.");
            for (auto a = attrs; *a; a += 2)
                if (a - attrs >= 512) limit("XML element has more than 256 attributes.");
            doc.open(QName(element), {attrs});
        });
    }

    static void XMLCALL end(void* p, const char* element) {
        invoke(p, [&](Visitor& doc) {
            doc.close(QName(element));
            --doc.depth;
        });
    }

    static void XMLCALL chars(void* p, const char* s, int n) {
        invoke(p, [&](Visitor& doc) { doc.text(View(s, size_t(n))); });
    }

    static void XMLCALL instruction(void* p, const char* target, const char* data) {
        invoke(p, [&](Visitor& doc) { doc.instruction(target, nullable(data)); });
    }

    static void utf16(Visitor& doc) {
        if (doc.v3 && doc.media == xhtml)
            doc.err("HTM_058", "XHTML must be encoded as UTF-8.", {1, 1});
        else
            doc.warn("RSC-027", "Use UTF-8 for XML resources.", {1, 1});
    }

    static void XMLCALL declaration(void* p, const char* version, const char* encoding, int) {
        invoke(p, [&](Visitor& doc) {
            if (version && View(version) != "1.0")
                doc.err("HTM-001", "Only XML 1.0 is supported.", doc.pos());
            if (!encoding || ieq(encoding, "utf-8")) return;
            if (ieq(encoding, "utf-16") || ieq(encoding, "utf-16be") || ieq(encoding, "utf-16le")) {
                if (!static_cast<Callbacks*>(p)->wide) utf16(doc);
            } else
                doc.err("RSC-028", "Unexpected XML encoding " + quote(encoding) + ".", doc.pos());
        });
    }

    static void XMLCALL doctype(void* p, const char*, const char* system, const char* pub, int) {
        invoke(p, [&](Visitor& d) {
            auto id = nullable(pub), uri = nullable(system);
            if (d.media == opf && id == "+//ISBN 0-9673008-1-9//DTD OEB 1.2 Package//EN" &&
                uri == "http://openebook.org/dtds/oeb-1.2/oebpkg12.dtd")
                return;
            if (d.media == opf && (system || pub) && id.starts_with("+//ISBN ")) {
                d.err("HTM-009", "Unexpected legacy package document type.", d.pos());
                return;
            }
            if (!d.v3) {
                if (d.media == xhtml && id != "-//W3C//DTD XHTML 1.1//EN")
                    d.err("HTM-004", "EPUB 2 XHTML requires the XHTML 1.1 document type when specified.",
                          d.pos());
                return;
            }
            if (!system && !pub) return;
            if (d.media == xhtml && uri == "about:legacy-compat" && !pub) return;
            if (d.media == xhtml && id.starts_with("-//W3C//DTD XHTML ")) {
                d.err("HTM-004", "Use the HTML document type for an EPUB 3 XHTML document.", d.pos());
                return;
            }
            if (id == "-//W3C//DTD MathML 3.0//EN" &&
                uri == "http://www.w3.org/Math/DTD/mathml3/mathml3.dtd" &&
                one_of(d.media, "application/mathml+xml", "application/mathml-presentation+xml",
                       "application/mathml-content+xml", svg, xhtml))
                return;
            if (d.media == ncx && id == "-//NISO//DTD ncx 2005-1//EN" &&
                uri == "http://www.daisy.org/z3986/2005/ncx-2005-1.dtd")
                return;
            if (d.media == svg && id == "-//W3C//DTD SVG 1.1//EN" &&
                uri == "http://www.w3.org/Graphics/SVG/1.1/DTD/svg11.dtd")
                return;
            d.err("OPF-073", "This external document type is not allowed for this resource.", d.pos());
        });
    }

    static void XMLCALL entity(void* p, const char*, int parameter, const char* value, int length,
                               const char*, const char* system, const char*, const char*) {
        invoke(p, [&](Visitor& d) {
            if (system || parameter || !value) {
                // Stop this XML document at the declaration. The archive reader
                // still completes the CRC, and independent documents can run.
                d.fatal("HTM-003", "External and parameter entities are disabled.", d.pos());
                static_cast<Callbacks*>(p)->abort = true;
                XML_StopParser(d.parser, XML_FALSE);
                return;
            }
            if (++static_cast<Callbacks*>(p)->entities > 128 || length > 1024 ||
                View(value, size_t(length)).find_first_of("&<") != View::npos)
                limit("Complex entity expansion is disabled.");
        });
    }

    static void XMLCALL skipped(void* p, const char* entity_name, int) {
        invoke(p, [&](Visitor& d) {
            if (!d.v3 && d.media == xhtml) {
                if (int ch = legacy_entity(entity_name)) {
                    utf8proc_uint8_t bytes[4];
                    auto n = utf8proc_encode_char(ch, bytes);
                    d.text(View(reinterpret_cast<const char*>(bytes), size_t(n)));
                } else {
                    d.fatal("RSC-016", "Undeclared XHTML entity.", d.pos());
                    static_cast<Callbacks*>(p)->abort = true;
                    XML_StopParser(d.parser, XML_FALSE);
                }
            } else
                d.err("HTM-011", "Undeclared XML entity.", d.pos());
        });
    }

    static void XMLCALL prefix(void* p, const char* prefix_name, const char* uri) {
        invoke(p, [&](Visitor& d) {
            if (d.v3 && nullable(prefix_name) == "epub" && nullable(uri) != ns_epub)
                d.warn("HTM-010", "The epub prefix is bound to an unexpected namespace.", d.pos());
        });
    }
};
} // namespace

Xml::~Xml() {
    if (parser_) XML_ParserFree(parser_);
}

bool Xml::parse(Archive& archive, const Entry& entry, Visitor& doc, std::optional<View> loaded) {
    if (entry.size > 64 * MiB) limit("XML document exceeds 64 MiB.", doc.path);
    if (!parser_)
        parser_ = XML_ParserCreateNS(nullptr, '\x1f');
    else if (!XML_ParserReset(parser_, nullptr))
        throw std::bad_alloc();
    if (!parser_) throw std::bad_alloc();
    doc.parser = parser_;
    Callbacks callbacks{doc, {}};
    XML_SetUserData(parser_, &callbacks);
    XML_SetElementHandler(parser_, Callbacks::start, Callbacks::end);
    XML_SetCharacterDataHandler(parser_, Callbacks::chars);
    XML_SetXmlDeclHandler(parser_, Callbacks::declaration);
    XML_SetProcessingInstructionHandler(parser_, Callbacks::instruction);
    XML_SetStartDoctypeDeclHandler(parser_, Callbacks::doctype);
    XML_SetEntityDeclHandler(parser_, Callbacks::entity);
    XML_SetSkippedEntityHandler(parser_, Callbacks::skipped);
    XML_SetStartNamespaceDeclHandler(parser_, Callbacks::prefix);
    XML_SetParamEntityParsing(parser_, XML_PARAM_ENTITY_PARSING_NEVER);
    size_t left = entry.size;
    auto feed = [&](View block) {
        if (callbacks.abort) return;
        // XML declarations are optional. Detect a UTF-16 byte order mark or
        // the initial '<' code unit even when no declaration callback fires.
        if (left == entry.size && block.size() >= 2) {
            if (block.starts_with("\x00\x00\xfe\xff"sv) || block.starts_with("\xff\xfe\x00\x00"sv))
                doc.err("RSC-028", "UTF-32 is not permitted in EPUB XML documents.", {1, 1});
            else if (block.starts_with("\xff\xfe") || block.starts_with("\xfe\xff") ||
                     block.starts_with("\0<"sv) || block.starts_with("<\0"sv)) {
                callbacks.wide = true;
                Callbacks::utf16(doc);
            }
        }
        left -= block.size();
        auto status = XML_Parse(parser_, block.data(), int(block.size()), left == 0);
        if (callbacks.pending) {
            try {
                std::rethrow_exception(callbacks.pending);
            } catch (Stop& stop) {
                stop.locate(doc.path, callbacks.stopped_at);
                throw;
            }
        }
        if (callbacks.abort) return;
        if (status != XML_STATUS_OK) {
            auto code = XML_GetErrorCode(parser_);
            if (code == XML_ERROR_NO_MEMORY) throw std::bad_alloc();
            auto reason = XML_ErrorString(code);
            doc.fatal("RSC-016", reason ? reason : "Malformed XML document.", doc.pos());
            callbacks.abort = true;
        }
    };
    try {
        // Expat can consume small blocks directly. On a chapter full of
        // IDs, avoid retaining the entire expanded XML beside the index.
        archive.consume(entry, feed, loaded, Archive::Delivery::xml);
        if (!callbacks.abort) doc.finish();
        return !callbacks.abort;
    } catch (Stop& stop) {
        stop.locate(doc.path);
        throw;
    }
}
} // namespace lint
