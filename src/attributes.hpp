#pragma once
#include "rules.hpp"

namespace lint::rules {
// Open addressing is resolved at compile time. Test the original spelling
// after every hash match so no runtime input can alias a permitted name.
template<size_t N> struct Keywords {
    std::array<View,N> slots{};
    consteval explicit Keywords(View list) {
        size_t count=0;
        words(list,[&](View name){
            if (++count>=N) throw "keyword table too small";
            auto i=hash(name)%N;
            while (!slots[i].empty()) {
                if (slots[i]==name) throw "duplicate keyword";
                i=(i+1)%N;
            }
            slots[i]=name;
        });
    }
    constexpr bool contains(View key) const {
        auto i=hash(key)%N;
        while (!slots[i].empty()) {
            if (slots[i]==key) return true;
            i=(i+1)%N;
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
inline constexpr Keywords<32> aria_ids(
    "activedescendant controls describedby details errormessage flowto labelledby owns");
inline constexpr Keywords<32> aria_boolean(
    "atomic busy disabled expanded grabbed hidden modal multiline multiselectable readonly required selected");

inline constexpr Keywords<128> global3(
    "about accesskey anchor autocapitalize autocorrect autofocus class contenteditable "
    "datatype dir draggable enterkeyhint exportparts hidden id inert inputmode is itemid itemprop itemref "
    "itemscope itemtype lang nonce part popover prefix property rel resource rev role slot spellcheck "
    "style tabindex title translate typeof virtualkeyboardpolicy vocab writingsuggestions");
inline constexpr Keywords<256> specific(
    "abbr accept accept-charset action align allow allowfullscreen alt archive as async autocomplete autoplay "
    "axis background bgcolor border blocking capture cellpadding cellspacing challenge char charoff charset "
    "checked cite classid clear closedby codebase codetype cols command commandfor content "
    "controls controlslist coords crossorigin csp data datetime decoding declare default defer dirname "
    "disabled disablepictureinpicture disableremoteplayback download enctype face fetchpriority for form "
    "formaction formenctype formmethod formnovalidate formtarget frame headers height high hreflang hspace "
    "http-equiv imagesizes imagesrcset integrity ismap kind label list loading longdesc loop low manifest "
    "max maxlength media method min minlength multiple muted name nomodule novalidate open optimum pattern "
    "ping placeholder playsinline popovertarget popovertargetaction poster preload profile prompt readonly "
    "referrerpolicy required reversed rows rules sandbox scheme scope selected shadowrootmode "
    "shadowrootdelegatesfocus shape size sizes span srcdoc srclang srcset standby start step summary "
    "target type usemap valign value valuetype version vspace width wrap");

constexpr bool html_attribute(Tag t,View k,bool v3) {
    using enum Tag;
    // Keep the most common attributes off the longer lookup paths.
    if (k=="id" || k=="class" || k=="style" || k=="title" || k=="lang" || k=="dir") return true;
    if (k=="colspan" || k=="rowspan" || k=="headers" || k=="scope" || k=="abbr") return t==Cell;
    if (k=="href") return t==A || t==Area || t==Link || t==Base;
    if (k=="src") return t==Img || t==Audio || t==Video || t==Source || t==Script || t==Iframe ||
                         t==Track || t==Input || t==Embed;
    if (k=="alt") return t==Area || t==Img || t==Input;
    if (k=="name") return t==Meta || t==Input || t==Map || t==Form || t==Object || t==Iframe ||
                          t==Other || t==Details || t==A;
    if (k=="type" && (t==P || t==Span || t==Body || t==Html || t==Head)) return false;
    if (k=="accesskey" || k=="tabindex" || k=="rel" || k=="rev") return true;
    if (v3 && (t==Custom || one_of(k,"its-locale-filter-list","its-locale-filter-type","its-term","its-term-info-ref",
                                    "its-term-confidence","its-annotators-ref","its-translate","its-loc-note",
                                    "its-loc-note-type","its-loc-note-ref","its-ta-ident-ref","its-ta-class-ref",
                                    "its-ta-confidence","its-ta-source","its-ta-ident","its-within-text"))) return true;
    if (v3 && (k.starts_with("aria-") || k.starts_with("data-") || k.starts_with("on") ||
               global3.contains(k))) return true;
    return specific.contains(k);
}
static_assert(!html_attribute(Tag::P,"colspan",true));
static_assert(html_attribute(Tag::Cell,"colspan",true));
static_assert(roles.contains("doc-noteref") && !roles.contains("unknown"));
static_assert(aria_ids.contains("labelledby") && !aria_ids.contains("label"));
} // namespace lint::rules
