#include "common.hpp"
#include <utf8proc.h>

namespace lint {
namespace {
int next(const char* p, size_t n) {
    utf8proc_int32_t point;
    return int(
        utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(p), std::min<size_t>(4, n), &point));
}

void string_value(std::string& out, View s) {
    static constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += char(c);
        } else if (c < 32) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else
            out += char(c);
    }
    out += '"';
}
} // namespace

size_t utf8_prefix(View s) {
    for (size_t i = 0; i < s.size();) {
        if (static_cast<unsigned char>(s[i]) < 0x80) {
            ++i;
            continue;
        }
        auto n = next(s.data() + i, s.size() - i);
        if (n < 1) return i;
        i += n;
    }
    return s.size();
}

std::string clean_utf8(View s) {
    if (utf8(s) && s.find('\0') == View::npos) return std::string(s);
    std::string result;
    for (size_t i = 0; i < s.size();) {
        auto n = next(s.data() + i, s.size() - i);
        if (n < 1 || s[i] == 0) {
            result += "\xef\xbf\xbd";
            ++i;
        } else {
            result.append(s.substr(i, n));
            i += n;
        }
    }
    return result;
}

const char* name(Severity s) {
    switch (s) {
    case Severity::fatal:
        return "FATAL";
    case Severity::error:
        return "ERROR";
    case Severity::warning:
        return "WARNING";
    case Severity::review:
        return "REVIEW";
    }
    return "ERROR";
}

Issue* Log::sample(Severity s) {
    ++totals[size_t(s)];
    if (issues.size() < max_issues) return &issues.emplace_back();
    // Evict reviews before warnings, and warnings before errors. Once
    // we start scanning a rank we can never insert that rank again, since
    // inserting it would require a less severe slot which is exhausted.
    truncated = true;
    // Preserve the original sampling contract for clients using the default profile.
    if (!accessibility) {
        if (s == Severity::warning || s == Severity::review || totals[size_t(s)] > 1) return nullptr;
        auto slot =
            std::find_if(issues.rbegin(), issues.rend(), [&](const Issue& i) { return i.severity > s; });
        return slot != issues.rend() ? &*slot : nullptr;
    }
    for (size_t rank = size_t(Severity::review); rank > size_t(s); --rank) {
        auto& cursor = before[rank - 1];
        while (cursor) {
            auto& slot = issues[--cursor];
            if (size_t(slot.severity) == rank) return &slot;
        }
    }
    return nullptr;
}

Issue* Log::add(Severity s, const char* code, View path, Pos pos, View message) {
    if (accessibility && View(code).starts_with("A11Y-")) {
        accessibility_errors += s == Severity::error;
        accessibility_warnings += s == Severity::warning;
    }
    auto slot = sample(s);
    if (slot)
        *slot = {
            s,  code, clean_utf8(path.substr(0, 1024)), clean_utf8(message.substr(0, 2048)), pos, {}, {},
            {}, {}};
    return slot;
}

void Log::stopped(const Stop& stop) {
    if (add(stop.severity, stop.code, stop.path, stop.pos, stop.reason)) return;
    // A previous fatal finding can already fill the last reserved slot. Keep
    // the actual reason this check stopped, even when the sample is full.
    auto target = issues.rbegin();
    for (auto it = issues.rbegin(); it != issues.rend(); ++it)
        if (it->severity > target->severity) target = it;
    if (target->severity >= stop.severity)
        *target = {stop.severity,
                   stop.code,
                   clean_utf8(View(stop.path).substr(0, 1024)),
                   stop.reason,
                   stop.pos,
                   {},
                   {},
                   {},
                   {}};
}

void Log::take_issues(Log& other) {
    // Only the report owns details after local validation. Retaining a sample
    // per chapter would defeat the book-wide limit on heavily malformed input.
    for (auto& i : other.issues) {
        --other.totals[size_t(i.severity)];
        if (auto slot = sample(i.severity)) *slot = std::move(i);
    }
    for (size_t i = 0; i < totals.size(); ++i) totals[i] += other.totals[i];
    accessibility_errors += other.accessibility_errors;
    accessibility_warnings += other.accessibility_warnings;
    truncated |= other.truncated;
    other = Log{};
}

u32 Dependencies::intern(View path) {
    if (auto it = names.find(path); it != names.end()) return it->second;
    if (paths.size() >= max_entries || path.size() > 4 * MiB - bytes) {
        truncated = true;
        return 0;
    }
    bytes += path.size();
    auto it = names.emplace(path, u32(paths.size())).first;
    paths.push_back(&it->first);
    return it->second;
}

void Dependencies::add(View from, View to) {
    if (truncated || to.empty() || from.empty() || from == to) return;
    auto a = intern(from);
    auto b = intern(to);
    if (truncated || (!links.empty() && links.back() == std::pair{a, b})) return;
    if (links.size() >= max_records) {
        truncated = true;
        return;
    }
    links.emplace_back(a, b);
}

void Dependencies::finish() {
    std::sort(links.begin(), links.end());
    links.erase(std::unique(links.begin(), links.end()), links.end());
}

namespace {
constexpr View check_names[] = {"archive",     "container", "package",    "documents",
                                "stylesheets", "media",     "references", "accessibility"};
static_assert(std::size(check_names) == size_t(Check::count));
} // namespace

void Coverage::finish_book() {
    // Only a fully enumerated manifest can establish that no eligible
    // resource exists. An unread package might have contained more work.
    const bool all = at(Check::package) == State::complete;
    if (at(Check::documents) == State::partial || at(Check::stylesheets) == State::partial)
        interrupt(Check::references);
    for (auto group :
         {Check::documents, Check::stylesheets, Check::media, Check::references, Check::accessibility}) {
        if (!all)
            interrupt(group);
        else if (at(group) == State::skipped)
            at(group) = State::not_applicable;
        else
            finish(group);
    }
}

bool Coverage::complete() const {
    for (auto state : states)
        if (state == State::skipped || state == State::running || state == State::partial) return false;
    return true;
}

const char* Coverage::label(size_t index) const {
    switch (states[index]) {
    case State::complete:
        return "complete";
    case State::running:
    case State::partial:
        return "partial";
    case State::disabled:
        return "disabled";
    case State::not_applicable:
        return "notApplicable";
    case State::skipped:
        return "skipped";
    }
    return nullptr;
}

const char* Coverage::lookup(View name) const {
    for (size_t i = 0; i < states.size(); ++i)
        if (check_names[i] == name) return label(i);
    return nullptr;
}

void Coverage::append(std::string& out, int status, bool finished) const {
    // These keys and values are fixed literals, never publication data.
    out += R"(,"schemaVersion":1,"validation":{"status":)";
    out += std::to_string(status);
    out += finished ? R"(,"complete":true)" : R"(,"complete":false)";
    out += R"(,"checks":{)";
    for (size_t i = 0; i < states.size(); ++i) {
        if (i) out += ',';
        out += '"';
        out += check_names[i];
        out += R"(":")";
        out += label(i);
        out += '"';
    }
    out += '}';
    if (remote || obfuscated) {
        out += R"(,"excluded":{"remote":)" + std::to_string(remote) + R"(,"obfuscated":)" +
               std::to_string(obfuscated) + "}";
    }
    out += '}';
}

int Report::status() const {
    if (failure) return 2;
    return totals[0] || totals[1] ? 1 : 0;
}

const char* Report::json() {
    if (!serialized.empty()) return serialized.c_str();
    const auto& counts = totals;
    std::string out;
    out.reserve(512 + issues.size() * 250);
    out += R"({"checker":{"checkerName":"EPUBLint","checkerVersion":"EPUBLint )" EPUBLINT_VERSION;
    out += R"(","nFatal":)" + std::to_string(counts[0]) + R"(,"nError":)" + std::to_string(counts[1]) +
           R"(,"nWarning":)" + std::to_string(counts[2]);
    if (accessibility)
        out += R"(,"accessibility":true,"nReview":)" + std::to_string(counts[3]) +
               R"(,"nAccessibilityError":)" + std::to_string(accessibility_errors) +
               R"(,"nAccessibilityWarning":)" + std::to_string(accessibility_warnings);
    if (loose_input) {
        out += R"(,"input":)";
        string_value(out, loose_input);
        out += R"(,"archiveChecked":false)";
    }
    if (truncated) out += R"(,"messagesTruncated":true)";
    out += R"(},"messages":[)";
    bool first = true;
    for (const auto& i : issues) {
        if (!first) out += ',';
        first = false;
        out += R"({"ID":)";
        string_value(out, i.code);
        out += R"(,"severity":)";
        string_value(out, name(i.severity));
        out += R"(,"message":)";
        string_value(out, i.text);
        auto field = [&](View key, View value) {
            if (value.empty()) return;
            out += ',';
            string_value(out, key);
            out += ':';
            string_value(out, value);
        };
        auto tip = guidance(i.code);
        field("help", tip.help);
        field("reference", tip.reference);
        field("targetPath", i.target);
        field("targetId", i.fragment);
        field("suggestion", i.suggestion);
        out += R"(,"locations":[)";
        if (!i.path.empty()) {
            out += R"({"path":)";
            string_value(out, i.path);
            if (i.pos.line) out += R"(,"line":)" + std::to_string(i.pos.line);
            if (i.pos.column) out += R"(,"column":)" + std::to_string(i.pos.column);
            field("excerpt", i.excerpt);
            out += '}';
        }
        out += "]}";
    }
    out += ']';
    if (dependencies) {
        out += R"(,"dependencies":{"paths":[)";
        first = true;
        for (auto* path : dependencies->paths) {
            if (!first) out += ',';
            first = false;
            string_value(out, *path);
        }
        out += R"(],"links":[)";
        first = true;
        for (auto [a, b] : dependencies->links) {
            if (!first) out += ',';
            first = false;
            out += '[' + std::to_string(a) + ',' + std::to_string(b) + ']';
        }
        out += ']';
        if (dependencies->truncated) out += R"(,"truncated":true)";
        out += '}';
    }
    coverage.append(out, status(), complete());
    out += '}';
    serialized = std::move(out);
    return serialized.c_str();
}
} // namespace lint
