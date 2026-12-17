#pragma once
#include "rules.hpp"

namespace lint::rules {
// Open addressing is resolved at compile time. Test the original spelling
// after every hash match so no runtime input can alias a permitted name.
template <size_t N> struct Keywords {
    std::array<View, N> slots{};

    consteval explicit Keywords(View list) {
        size_t count = 0;
        words(list, [&](View name) {
            if (++count >= N) throw "keyword table too small";
            auto i = hash(name) % N;
            while (!slots[i].empty()) {
                if (slots[i] == name) throw "duplicate keyword";
                i = (i + 1) % N;
            }
            slots[i] = name;
        });
    }

    constexpr bool contains(View key) const {
        auto i = hash(key) % N;
        while (!slots[i].empty()) {
            if (slots[i] == key) return true;
            i = (i + 1) % N;
        }
        return false;
    }
};

inline constexpr Keywords<256> roles(
    "alert alertdialog application article associationlist associationlistitemkey associationlistitemvalue "
    "banner blockquote button caption cell checkbox code columnheader combobox comment complementary "
    "contentinfo definition deletion dialog directory document emphasis feed figure form generic grid gridcell "
    "group heading image img insertion link list listbox listitem log main mark marquee math menu menubar "
    "menuitem menuitemcheckbox menuitemradio meter navigation none note option paragraph presentation "
    "progressbar radio radiogroup region row rowgroup rowheader scrollbar search searchbox separator slider "
    "spinbutton status strong subscript suggestion superscript switch tab table tablist tabpanel term textbox "
    "time timer toolbar tooltip tree treegrid treeitem graphics-document graphics-object graphics-symbol "
    "doc-abstract doc-acknowledgments doc-afterword doc-appendix doc-backlink doc-biblioentry "
    "doc-bibliography doc-biblioref doc-chapter doc-colophon doc-conclusion doc-cover doc-credit doc-credits "
    "doc-dedication doc-endnote doc-endnotes doc-epigraph doc-epilogue doc-errata doc-example doc-footnote "
    "doc-foreword doc-glossary doc-glossref doc-index doc-introduction doc-noteref doc-notice doc-pagebreak "
    "doc-pagefooter doc-pageheader doc-pagelist doc-part doc-preface doc-prologue doc-pullquote doc-qna "
    "doc-subtitle doc-tip doc-toc");

inline constexpr Keywords<128> aria(
    "activedescendant atomic autocomplete braillelabel brailleroledescription busy checked colcount "
    "colindex colindextext colspan controls current describedby description details disabled dropeffect "
    "errormessage expanded flowto grabbed haspopup hidden invalid keyshortcuts label labelledby level "
    "live modal multiline multiselectable orientation owns placeholder posinset pressed readonly relevant "
    "required roledescription rowcount rowindex rowindextext rowspan selected setsize sort valuemax "
    "valuemin valuenow valuetext");
inline constexpr Keywords<32>
    aria_ids("activedescendant controls describedby details errormessage flowto labelledby owns");
inline constexpr Keywords<32> aria_boolean(
    "atomic busy disabled expanded grabbed hidden modal multiline multiselectable readonly required selected");

inline constexpr Keywords<128> global3(
    "about accesskey autocapitalize autocorrect autofocus class content contenteditable "
    "datatype dir draggable enterkeyhint exportparts hidden id inert inputmode is itemid itemprop itemref "
    "itemscope itemtype lang nonce part popover prefix property rel resource rev role slot spellcheck "
    "style tabindex title translate typeof virtualkeyboardpolicy vocab writingsuggestions");

// An attribute's spelling alone cannot establish its validity. Compile each
// element/attribute pair into a versioned membership mask. Elements sharing a
// structural tag (e.g. td and th) still have separate mask positions.
struct Elements {
    std::array<u64, 3> bits{};

    constexpr void add(Rule r) {
        if (!r.flags || r.index >= bits.size() * 64) throw "unknown element in attribute table";
        bits[r.index / 64] |= u64(1) << (r.index % 64);
    }

    constexpr bool contains(unsigned index) const { return bits[index / 64] & (u64(1) << (index % 64)); }
};

struct AttributeRules {
    struct Slot {
        View name;
        Elements legacy, modern;
    };

    std::array<Slot, 256> slots{};

    consteval AttributeRules() {
        enum : unsigned { EPUB2 = 1, EPUB3 = 2, Both = 3 };

        size_t used = 0;
        auto allow = [&](View attrs, View names, unsigned versions = Both) {
            words(attrs, [&](View attr) {
                auto i = hash(attr) % slots.size();
                size_t probes = 0;
                while (!slots[i].name.empty() && slots[i].name != attr) {
                    if (++probes == slots.size()) throw "attribute table full";
                    i = (i + 1) % slots.size();
                }
                auto& cell = slots[i];
                if (cell.name.empty() && ++used >= slots.size())
                    throw "attribute table needs an empty slot";
                cell.name = attr;
                words(names, [&](View name) {
                    auto r = html.get(name);
                    if (versions & EPUB2) cell.legacy.add(r);
                    if (versions & EPUB3) cell.modern.add(r);
                });
            });
        };
        // Text, lists and document metadata.
        allow("cite", "blockquote q ins del");
        allow("datetime", "ins del");
        allow("datetime", "time", EPUB3);
        allow("start reversed type", "ol", EPUB3);
        allow("value", "li data", EPUB3);
        allow("name content http-equiv", "meta");
        allow("charset media", "meta", EPUB3);
        allow("scheme", "meta", EPUB2);
        allow("version", "html", EPUB2);
        allow("profile", "head", EPUB2);
        allow("rbspan", "rt", EPUB2);
        allow("open", "details dialog", EPUB3);
        allow("closedby", "dialog", EPUB3);
        allow("name", "details slot", EPUB3);
        allow("shadowrootmode shadowrootdelegatesfocus shadowrootclonable shadowrootserializable",
              "template", EPUB3);

        // Links and external content.
        allow("href", "a area base link");
        allow("name", "map object param");
        allow("name", "a", EPUB3);
        allow("target", "a area base");
        allow("target", "form", EPUB3);
        allow("charset", "a link", EPUB2);
        allow("charset", "script");
        allow("border", "img", EPUB3);
        allow("hreflang type", "a link");
        allow("hreflang type download ping", "a area", EPUB3);
        allow("shape coords", "area");
        allow("shape coords", "a", EPUB2);
        allow("nohref", "area", EPUB2);
        allow("rel rev", "a link", EPUB2);
        allow("accesskey tabindex", "a area", EPUB2);
        allow("tabindex", "object", EPUB2);
        allow("media", "style link source");
        allow("type", "style script object param embed source input button");
        allow("as sizes imagesrcset imagesizes disabled", "link", EPUB3);
        allow("fetchpriority", "link img script", EPUB3);
        allow("blocking", "link style script", EPUB3);
        allow("integrity", "link script", EPUB3);
        allow("crossorigin", "link script img audio video", EPUB3);
        allow("referrerpolicy", "link img iframe a area script", EPUB3);
        allow("src", "img script iframe input video audio track source embed");
        allow("srcset sizes", "img source", EPUB3);
        allow("alt", "area img input");
        allow("width height", "img object iframe input canvas embed video source");
        allow("ismap usemap", "img");
        allow("usemap", "object");
        allow("loading", "img iframe audio video", EPUB3);
        allow("decoding", "img", EPUB3);
        allow("longdesc", "img");
        allow("name", "iframe", EPUB3);
        allow("srcdoc sandbox allow allowfullscreen csp", "iframe", EPUB3);
        allow("data", "object");
        allow("archive classid codebase codetype declare standby", "object", EPUB2);
        allow("value", "param");
        allow("valuetype", "param", EPUB2);
        allow("defer", "script");
        allow("async nomodule", "script", EPUB3);
        allow("autoplay controls controlslist loop muted preload disableremoteplayback", "video audio",
              EPUB3);
        allow("poster playsinline disablepictureinpicture", "video", EPUB3);
        allow("kind srclang label default", "track", EPUB3);

        // Window events exposed on body, separate from global handlers.
        allow("onafterprint onbeforeprint onbeforeunload onhashchange onlanguagechange onmessage "
              "onmessageerror onoffline ononline onpagehide onpagereveal onpageshow onpageswap "
              "onpopstate onrejectionhandled onstorage onunhandledrejection onunload",
              "body", EPUB3);

        // Tables.
        allow("colspan rowspan headers", "td th");
        allow("scope abbr", "th");
        allow("scope abbr", "td", EPUB2);
        allow("axis", "th td", EPUB2);
        allow("span", "col colgroup");
        allow("border", "table");
        allow("summary frame rules cellspacing cellpadding", "table", EPUB2);
        allow("width", "table col colgroup", EPUB2);
        allow("align valign char charoff", "td th tr col colgroup tbody thead tfoot", EPUB2);

        // Forms and indicators.
        allow("action method enctype name accept-charset novalidate", "form", EPUB3);
        allow("name", "input button textarea select fieldset output", EPUB3);
        allow("form", "button fieldset input object output select textarea", EPUB3);
        allow("for", "label output", EPUB3);
        allow("accept checked capture list pattern step", "input", EPUB3);
        allow("autocomplete", "form input textarea select", EPUB3);
        allow("disabled", "button fieldset input optgroup option select textarea", EPUB3);
        allow("readonly maxlength minlength placeholder dirname", "input textarea", EPUB3);
        allow("required", "input select textarea", EPUB3);
        allow("multiple size", "input select", EPUB3);
        allow("rows cols wrap", "textarea", EPUB3);
        allow(
            "formaction formenctype formmethod formnovalidate formtarget popovertarget popovertargetaction",
            "button input", EPUB3);
        allow("command commandfor", "button", EPUB3);
        allow("label", "option optgroup", EPUB3);
        allow("selected", "option", EPUB3);
        allow("value", "button input option progress meter", EPUB3);
        allow("min max", "input meter", EPUB3);
        allow("max", "progress", EPUB3);
        allow("low high optimum", "meter", EPUB3);
    }

    constexpr bool permits(unsigned index, View key, bool v3) const {
        auto i = hash(key) % slots.size();
        while (!slots[i].name.empty()) {
            if (slots[i].name == key) return (v3 ? slots[i].modern : slots[i].legacy).contains(index);
            i = (i + 1) % slots.size();
        }
        return false;
    }
};

inline constexpr AttributeRules attributes{};

inline constexpr Keywords<64> its(
    "its-locale-filter-list its-locale-filter-type its-term its-term-info-ref its-term-confidence "
    "its-annotators-ref its-translate its-loc-note its-loc-note-type its-loc-note-ref its-ta-ident-ref "
    "its-ta-class-ref its-ta-confidence its-ta-source its-ta-ident its-within-text its-dir its-storage-size "
    "its-storage-encoding its-line-break-type its-loc-quality-issue-type its-loc-quality-issue-comment "
    "its-loc-quality-issue-severity its-loc-quality-issue-profile-ref its-loc-quality-issue-enabled "
    "its-loc-quality-issues-ref its-mt-confidence its-provenance-records-ref its-org its-org-ref "
    "its-person its-person-ref its-tool its-tool-ref");

inline constexpr Keywords<256> events(
    "onabort onanimationcancel onanimationend onanimationiteration onanimationstart onauxclick "
    "onbeforeinput onbeforematch onbeforetoggle onblur oncancel oncanplay oncanplaythrough "
    "onchange onclick onclose oncommand oncompositionend oncompositionstart oncompositionupdate "
    "oncontextlost oncontextmenu oncontextrestored oncopy oncuechange oncut ondblclick ondrag "
    "ondragend ondragenter ondragleave ondragover ondragstart ondrop ondurationchange onemptied "
    "onended onerror onfocus onformdata ongotpointercapture oninput oninvalid onkeydown onkeypress "
    "onkeyup onload onloadeddata onloadedmetadata onloadstart onlostpointercapture onmousedown "
    "onmouseenter onmouseleave onmousemove onmouseout onmouseover onmouseup onpaste onpause onplay "
    "onplaying onpointercancel onpointerdown onpointerenter onpointerleave onpointermove onpointerout "
    "onpointerover onpointerrawupdate onpointerup onprogress onratechange onreset onresize onscroll "
    "onscrollend onsecuritypolicyviolation onseeked onseeking onselect onselectionchange onselectstart "
    "onslotchange onstalled onsubmit onsuspend ontimeupdate ontoggle ontouchcancel ontouchend "
    "ontouchmove ontouchstart ontransitioncancel ontransitionend ontransitionrun ontransitionstart "
    "onvolumechange onwaiting onwheel");

constexpr bool html_attribute(const Rule& rule, View k, bool v3) {
    if (k == "id" || k == "class" || k == "style" || k == "title" || k == "lang" || k == "dir") return true;
    if (v3 && (rule.tag == Tag::Custom || k.starts_with("aria-") || k.starts_with("data-") ||
               (k.starts_with("on") && events.contains(k)) || global3.contains(k) ||
               (k.starts_with("its-") && its.contains(k))))
        return true;
    return rule.flags && attributes.permits(rule.index, k, v3);
}

static_assert(!html_attribute(html.get("p"), "colspan", true));
static_assert(html_attribute(html.get("td"), "colspan", true));
static_assert(html_attribute(html.get("th"), "colspan", false));
static_assert(!html_attribute(html.get("td"), "scope", true));
static_assert(html_attribute(html.get("th"), "scope", true));
static_assert(!html_attribute(html.get("span"), "autoplay", true));
static_assert(html_attribute(html.get("body"), "onbeforeunload", true));
static_assert(!html_attribute(html.get("p"), "onbeforeunload", true));
static_assert(!html_attribute(html.get("div"), "rows", true));
static_assert(!html_attribute(html.get("p"), "type", false));

static_assert(roles.contains("doc-noteref") && !roles.contains("unknown"));
static_assert(aria_ids.contains("labelledby") && !aria_ids.contains("label"));
} // namespace lint::rules
