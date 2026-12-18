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

bool utf8(View s) {
    for (size_t i = 0; i < s.size();) {
        if (static_cast<unsigned char>(s[i]) < 0x80) {
            ++i;
            continue;
        }
        auto n = next(s.data() + i, s.size() - i);
        if (n < 1) return false;
        i += n;
    }
    return true;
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
    // The detail cap must not short-circuit later validation or hide the first
    // example of a more severe finding. Counts include every observation.
    truncated = true;
    if (s == Severity::review) return nullptr;
    auto& cursor = before[size_t(s)];
    while (cursor) {
        auto& slot = issues[--cursor];
        if (slot.severity > s) return &slot;
    }
    return nullptr;
}

Issue* Log::add(Severity s, const char* code, View path, Pos pos, View message) {
    auto slot = sample(s);
    if (slot)
        *slot = {
            s,  code, clean_utf8(path.substr(0, 1024)), clean_utf8(message.substr(0, 2048)), pos, {}, {},
            {}, {}};
    return slot;
}

void Log::take_issues(Log& other) {
    // Only the report owns details after local validation. Retaining a sample
    // per chapter would defeat the book-wide limit on heavily malformed input.
    for (auto& i : other.issues) {
        --other.totals[size_t(i.severity)];
        if (auto slot = sample(i.severity)) *slot = std::move(i);
    }
    for (size_t i = 0; i < totals.size(); ++i) totals[i] += other.totals[i];
    truncated |= other.truncated;
    other = Log{};
}

int Report::status() const {
    if (failure) return 2;
    return totals[0] || totals[1] ? 1 : 0;
}

const char* Report::json() {
    if (!serialized.empty()) return serialized.c_str();
    const auto& counts = totals;
    std::string out;
    out.reserve(200 + issues.size() * 200);
    out += R"({"checker":{"checkerName":"EPUBLint","checkerVersion":"EPUBLint )" EPUBLINT_VERSION;
    out += R"(","nFatal":)" + std::to_string(counts[0]) + R"(,"nError":)" + std::to_string(counts[1]) +
           R"(,"nWarning":)" + std::to_string(counts[2]);
    if (accessibility) out += R"(,"accessibility":true,"nReview":)" + std::to_string(counts[3]);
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
    out += "]}";
    serialized = std::move(out);
    return serialized.c_str();
}
} // namespace lint
