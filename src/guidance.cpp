#include "book.hpp"

namespace lint {
Guidance guidance(View code) {
    if (one_of(code, "A11Y-001", "A11Y-002", "A11Y-003", "A11Y-009"))
        return {
            "Describe the image's purpose in context. Use empty alt text only for decoration or redundant information.",
            "https://www.w3.org/WAI/tutorials/images/decision-tree/"};
    if (one_of(code, "A11Y-004", "A11Y-005"))
        return {
            "Declare the language of this chapter on its root element. Mark language changes within the text.",
            "https://www.w3.org/WAI/WCAG22/Understanding/language-of-page.html"};
    if (one_of(code, "A11Y-006", "A11Y-007", "A11Y-016"))
        return {
            "Check the document outline. Name each section and use heading levels to convey its place in the book.",
            "https://www.w3.org/WAI/tutorials/page-structure/headings/"};
    if (one_of(code, "A11Y-008", "A11Y-017"))
        return {
            "Identify row and column headers with th. Check that each data cell can be understood with its headers.",
            "https://www.w3.org/WAI/tutorials/tables/"};
    if (one_of(code, "A11Y-010", "A11Y-011", "A11Y-012", "A11Y-013", "A11Y-014"))
        return {
            "Use the properties that describe this publication. Verify any statements about features and hazards.",
            "https://www.w3.org/TR/epub-a11y-11/#sec-disc-package"};
    if (code == "A11Y-015")
        return {"Give readers a single main landmark within a document.",
                "https://www.w3.org/WAI/ARIA/apg/practices/landmark-regions/"};
    if (code == "A11Y-018")
        return {"Consider adding a landmarks nav with labelled links to key parts of the book.",
                "https://www.w3.org/TR/epub-33/#sec-nav-landmarks"};
    if (code == "A11Y-019")
        return {
            "In WAI-ARIA 1.2, use a single local ID for aria-activedescendant, aria-details or aria-errormessage.",
            "https://www.w3.org/TR/wai-aria-1.2/#valuetype_idref"};
    if (code == "A11Y-020")
        return {"Set xml:lang for the metadata itself. Use dc:language for the languages of the book.",
                "https://www.w3.org/TR/epub-33/#sec-package-elem"};
    if (code == "A11Y-021")
        return {
            "Use role=\"doc-toc\" alongside epub:type=\"toc\" for assistive technologies that recognize digital publishing roles.",
            "https://www.w3.org/TR/dpub-aria-1.1/#doc-toc"};
    if (code == "RSC-007" || code == "RSC-001")
        return {
            "Check the path, including capitalization. Resolve relative links from the referring file and META-INF references from the archive root.",
            "https://www.w3.org/TR/epub-33/#sec-container-iri"};
    if (code == "RSC-012")
        return {
            "Check the part after #. It must match an ID in the target document, including capitalization.",
            "https://html.spec.whatwg.org/multipage/browsing-the-web.html#scroll-to-the-fragment-identifier"};
    if (code == "RSC-008")
        return {"Add the resource to the package manifest or correct the reference to it.",
                "https://www.w3.org/TR/epub-33/#sec-manifest-elem"};
    if (code == "RSC-016")
        return {
            "Fix the first XML error and check again. A missing quote or closing tag can hide later problems.",
            "https://www.w3.org/TR/xml/#sec-well-formed"};
    if (code == "PKG-006")
        return {
            "Put mimetype first in the ZIP. Store it uncompressed with only the text application/epub+zip.",
            "https://www.w3.org/TR/epub-33/#sec-zip-container-mime"};
    if (code == "PKG-004")
        return {"Try a fresh export. The ZIP archive may be incomplete or damaged.",
                "https://www.w3.org/TR/epub-33/#sec-zip-container-zipreqs"};
    if (code == "CSS-008")
        return {
            "Check the selector and the declaration near this position. A missing brace can affect the next rule.",
            "https://www.w3.org/TR/css-syntax-3/#parsing"};
    if (code == "NAV-011")
        return {
            "Compare the table of contents with the spine and the order of sections inside each chapter.",
            "https://www.w3.org/TR/epub-33/#sec-nav-toc"};
    if (code == "RSC-026")
        return {"Use a relative path that stays inside the EPUB. Check each parent directory step.",
                "https://www.w3.org/TR/epub-33/#sec-container-iri"};
    return {};
}

namespace {
// Accept one typo, including an adjacent transposition. A case-only match
// takes precedence. Never break ties by hash table iteration order.
int rank(View wanted, View candidate) {
    if (ieq(wanted, candidate)) return 1;
    if (wanted.size() > candidate.size()) std::swap(wanted, candidate);
    if (wanted.size() < 3 || candidate.size() - wanted.size() > 1) return 3;
    size_t i = 0;
    while (i < wanted.size() && wanted[i] == candidate[i]) ++i;
    if (wanted.size() < candidate.size()) return wanted.substr(i) == candidate.substr(i + 1) ? 2 : 3;
    if (wanted.substr(i + 1) == candidate.substr(i + 1)) return 2;
    return i + 1 < wanted.size() && wanted[i] == candidate[i + 1] && wanted[i + 1] == candidate[i] &&
                   wanted.substr(i + 2) == candidate.substr(i + 2)
               ? 2
               : 3;
}

std::string excerpt(View line, size_t center) {
    if (line.size() <= 240) return std::string(line);
    size_t first = std::min(center > 96 ? center - 96 : 0, line.size() - 240);
    size_t end = std::min(first + 240, line.size());
    while (first < end && (line[first] & 0xc0) == 0x80) ++first;
    while (end < line.size() && (line[end] & 0xc0) == 0x80) --end;
    std::string result = first ? "…" : "";
    result += line.substr(first, end - first);
    if (end != line.size()) result += "…";
    return result;
}
} // namespace

void suggest(Issue& issue, const Package& book, const Item* destination, Map<std::string>& tips,
             size_t& remaining) {
    View wanted = destination ? issue.fragment : issue.target;
    if (wanted.size() > 256) return;
    // The graph is per rendition. A target shared by 80 chapters should
    // produce one search, even if no name in the destination is a good fit.
    std::string identity = issue.target;
    identity += '\0';
    identity += issue.fragment;
    auto [cached, fresh] = tips.try_emplace(std::move(identity));
    if (!fresh) {
        issue.suggestion = cached->second;
        return;
    }
    const auto count = destination ? destination->doc->ids.size() : book.by_path.size();
    if (count > remaining) return;
    remaining -= count;
    View match;
    int best = 3;
    auto consider = [&](View key) {
        if (key.size() > 256) return;
        int score = rank(wanted, key);
        if (score < best) {
            match = key;
            best = score;
        } else if (score == best)
            match = {};
    };
    if (destination) {
        for (size_t i = 0; i < count; ++i) {
            auto key = destination->doc->ids.name(i);
            if (key.empty() || key.size() > 256 || std::any_of(key.begin(), key.end(), space) ||
                ((!book.v3 || destination->type != xhtml) && !ncname(key)))
                continue;
            consider(key);
        }
    } else {
        for (const auto& [key, index] : book.by_path) {
            auto entry = book.items[index].entry;
            if (entry && !entry->directory()) consider(key);
        }
    }
    if (!match.empty()) issue.suggestion = cached->second = match;
}

void add_excerpts(Archive& zip, Report& report, const Container& ocf) {
    // The normal path retains no source text. This optional second read
    // touches only files with sampled locations, at most once per file.
    std::vector<Issue*> pending;
    for (auto& issue : report.issues) {
        if (issue.pos.line && issue.path.size() < 1024 && !ocf.encrypted.contains(issue.path) &&
            !ocf.obfuscated.contains(issue.path))
            pending.push_back(&issue);
    }
    std::sort(pending.begin(), pending.end(), [](const Issue* a, const Issue* b) {
        if (a->path != b->path) return a->path < b->path;
        if (a->pos.line != b->pos.line) return a->pos.line < b->pos.line;
        return a->pos.column < b->pos.column;
    });
    size_t remaining = 16 * MiB;
    std::string source;
    for (size_t i = 0; i < pending.size();) {
        size_t start = i;
        auto& path = pending[i]->path;
        while (i < pending.size() && pending[i]->path == path) ++i;
        auto e = zip.find(path);
        if (!e) continue;
        auto charge = std::max(e->size, e->packed);
        if (charge > 2 * MiB || charge > remaining) continue;
        remaining -= charge;
        source.clear();
        zip.consume(*e, [&](View part) { source += part; });
        if (source.find('\0') != std::string::npos || !utf8(source)) continue;
        View text = source;
        if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
        u32 number = 1;
        while (start < i && !text.empty()) {
            auto end = text.find_first_of("\r\n\f");
            auto line = text.substr(0, end);
            // Work left to right, even when 1,000 findings share a single
            // minified line. Expat counts Unicode characters, not bytes.
            u32 column = 1;
            size_t center = 0;
            while (start < i && pending[start]->pos.line == number) {
                auto& issue = *pending[start++];
                while (column < issue.pos.column && center < line.size()) {
                    do {
                        ++center;
                    } while (center < line.size() && (line[center] & 0xc0) == 0x80);
                    ++column;
                }
                issue.excerpt = excerpt(line, center);
            }
            if (end == View::npos) break;
            text.remove_prefix(end + (text.substr(end).starts_with("\r\n") ? 2 : 1));
            ++number;
        }
    }
}
} // namespace lint
