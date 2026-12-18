#pragma once
#include "common.hpp"

namespace lint::rules {
// The table is compiled once. Keywords are always compared after hashing so an
// unknown name cannot masquerade as a known element through a hash collision.
enum Flag : u32 {
    Known = 1,
    Block = 2,
    Empty = 4,
    Legacy = 8,
    Modern = 16,
    PhrasingOnly = 32,
    Heading = 64,
    Anchor = 128,
    Button = 256,
    Dfn = 512,
    Form = 1024,
    Interactive = 2048
};
enum class Tag : unsigned char {
    Other,
    Html,
    Head,
    Body,
    Title,
    Style,
    Meta,
    Link,
    Base,
    Script,
    Nav,
    Ol,
    Ul,
    Li,
    A,
    Span,
    Img,
    Picture,
    Source,
    Audio,
    Video,
    Track,
    Object,
    Iframe,
    Blockquote,
    P,
    Br,
    Table,
    Tr,
    Cell,
    Rows,
    Area,
    Input,
    Form,
    Label,
    Figure,
    Caption,
    Dl,
    Dt,
    Dd,
    Svg,
    Math,
    Foreign,
    Ncx,
    NavMap,
    NavPoint,
    NavLabel,
    Text,
    Content,
    Smil,
    Par,
    Seq,
    Switch,
    Map,
    Search,
    Details,
    DetailsSummary,
    Embed,
    Menu,
    Div,
    Section,
    Time,
    Custom,
    ForeignObject,
    SvgTitle
};

struct Rule {
    View name;
    Tag tag{};
    unsigned char index = 0;
    u32 flags = 0;
};

constexpr u32 hash(View s) {
    u32 h = 2166136261u;
    for (auto c : s) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    return h;
}

struct Vocabulary {
    std::array<Rule, 512> table{};

    consteval Vocabulary() {
        using enum Tag;
        unsigned char index = 0;
        auto add = [&](View names, Tag tag = Other, u32 flags = 0) {
            words(names, [&](View n) {
                auto i = hash(n) % table.size();
                while (!table[i].name.empty()) {
                    if (table[i].name == n) throw "duplicate HTML name";
                    i = (i + 1) % table.size();
                }
                if (index >= 192) throw "expand the HTML element masks";
                table[i] = {n, tag, index++, Known | flags};
            });
        };
        add("html", Html);
        add("head", Head);
        add("body", Body);
        add("title", Title);
        add("style", Style);
        add("meta", Meta, Empty);
        add("base", Base, Empty);
        add("link", Link, Empty);
        add("script", Script);
        add("nav", Nav, Block | Modern);
        add("ol", Ol, Block);
        add("ul", Ul, Block);
        add("li", Li, Block);
        add("a", A, Anchor | Interactive);
        add("span", Span, PhrasingOnly);
        add("img", Img, Empty);
        add("picture", Picture, Modern);
        add("source", Source, Empty | Modern);
        add("audio", Audio, Modern);
        add("video", Video, Modern);
        add("track", Track, Empty | Modern);
        add("object", Object);
        add("iframe", Iframe, Modern | Interactive);
        add("blockquote", Blockquote, Block);
        add("p", P, Block | PhrasingOnly);
        add("br", Br, Empty);
        add("table", Table, Block);
        add("tr", Tr);
        add("td th", Cell);
        add("thead tfoot tbody", Rows);
        add("area", Area, Empty);
        add("input", Input, Empty | Interactive | Modern);
        add("form", Form, Block | Modern);
        add("label", Label, Interactive | PhrasingOnly | Modern);
        add("figure", Figure, Block | Modern);
        add("figcaption", Caption, Block | Modern);
        add("dl", Dl, Block);
        add("dt", Dt, Block);
        add("dd", Dd, Block);
        add("map", Map);
        add("button", Other, Button | Interactive | Modern);
        add("dfn", Other, Dfn | PhrasingOnly);
        add("h1 h2 h3 h4 h5 h6", Other, Heading | Block | PhrasingOnly);
        add("div", Div, Block);
        add("address noscript", Other, Block);
        add("pre", Other, Block | PhrasingOnly);
        add("article aside dialog fieldset footer header hgroup main search", Other, Block | Modern);
        add("time", Time, Modern | PhrasingOnly);
        add("section", Section, Block | Modern);
        add("menu", Menu, Block | Modern);
        add("details", Details, Block | Modern);
        add("summary", DetailsSummary, Modern);
        add("hr", Other, Block | Empty);
        add("abbr b bdo cite code em i kbd q samp small strong sub sup var", Other, PhrasingOnly);
        add("del ins ruby rt rp u s colgroup caption");
        add("legend optgroup option select textarea", Other, Modern);
        add("col", Other, Empty);
        add("param", Other, Empty | Legacy);
        add("acronym big rb rbc rtc tt", Other, Legacy);
        add("bdi canvas data datalist mark meter output progress slot template", Other, Modern);
        add("embed", Embed, Empty | Modern);
        add("wbr", Other, Empty | Modern);
    }

    constexpr Rule get(View name) const {
        auto i = hash(name) % table.size();
        while (table[i].name.data()) {
            if (name == table[i].name) return table[i];
            i = (i + 1) % table.size();
        }
        return {};
    }
};

inline constexpr Vocabulary html{};
static_assert(html.get("img").flags & Empty);
static_assert(!html.get("not-a-tag").flags);
} // namespace lint::rules
