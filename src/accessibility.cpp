#include "accessibility.hpp"

#include <utf8proc.h>

namespace lint {
namespace {
struct PropertyCheck {
    View name;
    const char* id;
    View message;
    Severity severity;
};

constexpr PropertyCheck discoverability[] = {
    {"accessMode", "A11Y-010", "Declare schema:accessMode in the package.", Severity::error},
    {"accessibilityFeature", "A11Y-011", "Declare schema:accessibilityFeature in the package.",
     Severity::error},
    {"accessibilityHazard", "A11Y-012", "Declare schema:accessibilityHazard in the package.",
     Severity::error},
    {"accessModeSufficient", "A11Y-013", "Consider declaring schema:accessModeSufficient.",
     Severity::warning},
    {"accessibilitySummary", "A11Y-014", "Consider adding a schema:accessibilitySummary for readers.",
     Severity::warning}};

// XML token separation is deliberately narrower than human whitespace.
// Layout spacers and direction controls cannot name a heading or image.
bool readable(View text) {
    while (!text.empty()) {
        if (static_cast<unsigned char>(text[0]) < 128) {
            if (!space(text[0])) return true;
            text.remove_prefix(1);
            continue;
        }
        utf8proc_int32_t point;
        auto n = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data()),
                                  std::min<size_t>(4, text.size()), &point);
        if (n < 1) return false;
        auto category = utf8proc_category(point);
        if (category != UTF8PROC_CATEGORY_ZS && category != UTF8PROC_CATEGORY_ZL &&
            category != UTF8PROC_CATEGORY_ZP && category != UTF8PROC_CATEGORY_CF &&
            category != UTF8PROC_CATEGORY_CC)
            return true;
        text.remove_prefix(size_t(n));
    }
    return false;
}

bool labelled(Attrs a) {
    if (readable(a.get("aria-label"))) return true;
    View targets = a.get("aria-labelledby");
    if (targets.empty()) return false;
    View id = a.get("id");
    if (id.empty()) id = a.get("id", ns_xml);
    bool other = false;
    words(targets, [&](View key) { other |= key != id && readable(key); });
    return other;
}

bool presentation(View role) {
    return ieq(role, "presentation") || ieq(role, "none");
}
} // namespace

void AccessMetadata::bind(View prefix, View uri) {
    if (one_of(uri, "http://schema.org/", "https://schema.org/"))
        aliases.emplace(prefix);
    else if (prefix == "schema")
        schema_rebound = true;
}

void AccessMetadata::observe(View term, View value) {
    const auto colon = term.find(':');
    if (colon == View::npos || !readable(value)) return;
    View prefix = term.substr(0, colon);
    if ((prefix != "schema" || schema_rebound) && !aliases.contains(prefix)) return;
    for (size_t i = 0; i < std::size(discoverability); ++i)
        if (term.substr(colon + 1) == discoverability[i].name) present |= 1u << i;
}

void AccessMetadata::finish(Context c) const {
    for (size_t i = 0; i < std::size(discoverability); ++i) {
        auto& rule = discoverability[i];
        if (!(present & (1u << i))) c.log.add(rule.severity, rule.id, c.path, at, rule.message);
    }
}

void Accessibility::image(Attrs a, Frame& f) {
    View alt = a.get("alt"), title = trim(a.get("title"));
    bool focusable = a.contains("tabindex");
    bool explicit_label = labelled(a);
    bool suppressed = presentation(trim(a.get("role"))) && !focusable && !explicit_label &&
                      !a.contains("aria-describedby") && !a.contains("aria-details");
    bool decorative = suppressed || (!focusable && alt.data() && alt.empty());
    f.named = !suppressed && (readable(alt) || explicit_label || readable(title));
    if (decorative && !f.named) {
        if (!decoration_review)
            reader.review("A11Y-003",
                          "Can readers ignore the images marked as decorative in this document?",
                          reader.pos());
        decoration_review = true;
    } else if (!f.named) {
        // EPUB 2 already requires alt in the base profile.
        if (reader.v3 || alt.data())
            reader.err("A11Y-001", "This image has no usable text alternative in the markup.",
                       reader.pos());
    } else if (!image_review) {
        reader.review("A11Y-002", "Do the image descriptions convey what matters in this document?",
                      reader.pos());
        image_review = true;
    }
}

void Accessibility::open(size_t depth, QName n, Attrs a) {
    Frame& f = stack[depth];
    Frame& parent = stack[depth - 1];
    f = {};
    if (depth == 1 && n.is(ns_html, "html")) {
        const bool xml = !trim(a.get("lang", ns_xml)).empty();
        const bool html = !trim(a.get("lang")).empty();
        if (!xml && !html)
            reader.err("A11Y-004", "This document has no default language.", reader.pos());
        else if (reader.v3 && (!xml || !html))
            reader.warn("A11Y-005",
                        "Use matching lang and xml:lang on the html element for wider reader support.",
                        reader.pos());
    }
    f.hidden =
        parent.hidden || ieq(trim(a.get("aria-hidden")), "true") ||
        (n.uri == ns_html && (a.contains("hidden") || one_of(n.local, "template", "script", "style")));
    if (f.hidden) return;
    f.table = parent.table;
    f.needs_text = parent.needs_text && !parent.named;
    const auto role = trim(a.get("role"));
    if (n.uri == ns_svg) {
        if (n.local == "svg" && !presentation(role)) {
            if (!graphic_review)
                reader.review("A11Y-009",
                              "Does each meaningful SVG graphic have an equivalent description?",
                              reader.pos());
            graphic_review = true;
        }
        f.named = f.needs_text && labelled(a);
        return;
    }
    if (n.uri != ns_html) return;
    View tag = n.local;
    if (reader.v3 && tag == "nav" && has(a.get("type", ns_epub), "toc") && !has(role, "doc-toc"))
        reader.warn("A11Y-021", "Consider adding the doc-toc role to the table of contents.", reader.pos());
    if (tag == "img") {
        image(a, f);
        return;
    }
    if ((tag == "main" && role.empty()) || ieq(role, "main")) {
        if (++mains > 1)
            reader.warn("A11Y-015", "More than one main landmark is exposed in the markup.", reader.pos());
    }
    bool native_heading = tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6';
    if ((native_heading && role.empty()) || ieq(role, "heading")) {
        f.heading = true;
        f.at = reader.pos();
        unsigned level = native_heading ? unsigned(tag[1] - '0') : 0;
        if (View value = trim(a.get("aria-level")); !value.empty()) {
            unsigned parsed = 0;
            auto end = value.data() + value.size();
            auto result = std::from_chars(value.data(), end, parsed);
            if (result.ec == std::errc{} && result.ptr == end && parsed) level = parsed;
        }
        if (!level)
            reader.err("A11Y-016", "Give this heading role an aria-level.", f.at);
        else if (last_level && level > last_level && level - last_level > 1)
            reader.warn("A11Y-006", "The heading outline skips a level in this document.", f.at);
        if (level) last_level = level;
    }
    if (tag == "table") {
        // A nested table must neither supply nor inherit its parent's headers.
        f.table = static_cast<unsigned>(depth);
        f.data_table = !presentation(role);
        f.at = reader.pos();
    } else if (f.table && stack[f.table].data_table) {
        if ((tag == "th" && !presentation(role)) || ieq(role, "rowheader") || ieq(role, "columnheader")) {
            f.header = true;
            f.at = reader.pos();
            stack[f.table].contains_header = true;
        } else if (tag == "td")
            stack[f.table].contains_cell = true;
    }
    if (f.heading || f.header) f.needs_text = true;
    if (f.needs_text && !f.named) f.named = labelled(a) || readable(a.get("title"));
}

void Accessibility::text(size_t depth, View s) {
    auto& f = stack[depth];
    if (f.needs_text && !f.named && readable(s)) f.named = true;
}

void Accessibility::close(size_t depth) {
    auto& f = stack[depth];
    if (f.hidden) return;
    if (f.named && stack[depth - 1].needs_text) stack[depth - 1].named = true;
    if (f.heading && !f.named)
        reader.warn("A11Y-007", "This heading appears to have no readable label.", f.at);
    if (f.header && !f.named && !stack[f.table].empty_header) {
        stack[f.table].empty_header = true;
        reader.review("A11Y-017", "Are the empty headers in this table intentional?", f.at);
    }
    if (f.data_table && f.contains_cell && !f.contains_header)
        reader.warn("A11Y-008", "This table has data cells but no marked headers.", f.at);
}

void Accessibility::finish(bool navigation, u32 landmarks) {
    if (navigation && !landmarks)
        reader.review("A11Y-018",
                      "Would a landmarks section help readers find the main text and other key sections?",
                      {1, 1});
}
} // namespace lint
