#pragma once
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lint {
using View = std::string_view;
using namespace std::string_view_literals;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
constexpr size_t KiB = 1024, MiB = 1024 * KiB;
constexpr size_t max_issues = 1000;
constexpr size_t max_entries = 65535;
constexpr size_t max_records = 500000;
constexpr size_t max_token = 8192;
constexpr View mimetype = "application/epub+zip";
constexpr View xhtml = "application/xhtml+xml";
constexpr View svg = "image/svg+xml";
constexpr View ncx = "application/x-dtbncx+xml";
constexpr View smil = "application/smil+xml";
constexpr View css = "text/css";
constexpr View opf = "application/oebps-package+xml";
constexpr View container_path = "META-INF/container.xml";

struct StringHash {
    using is_transparent = void;

    size_t operator()(View key) const noexcept { return std::hash<View>{}(key); }
};

template <typename T> using Map = std::unordered_map<std::string, T, StringHash, std::equal_to<>>;
using Set = std::unordered_set<std::string, StringHash, std::equal_to<>>;

constexpr bool space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

constexpr bool alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

constexpr bool digit(char c) {
    return c >= '0' && c <= '9';
}

constexpr char lower(char c) {
    return (c >= 'A' && c <= 'Z') ? char(c + 32) : c;
}

inline std::string lowercase(View text) {
    std::string s(text);
    for (char& c : s) c = lower(c);
    return s;
}

constexpr View trim(View s) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

constexpr bool ieq(View a, View b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char c, char d) { return lower(c) == lower(d); });
}

template <typename... Args> constexpr bool one_of(View s, Args... values) {
    return ((s == values) || ...);
}

template <typename F> constexpr void words(View s, F f) {
    s = trim(s);
    while (!s.empty()) {
        auto n = s.find_first_of(" \t\r\n\f");
        f(s.substr(0, n));
        if (n == View::npos) break;
        s.remove_prefix(n + 1);
        while (!s.empty() && space(s.front())) s.remove_prefix(1);
    }
}

constexpr bool has(View tokens, View token) {
    bool found = false;
    words(tokens, [&](View t) {
        if (t == token) found = true;
    });
    return found;
}

inline std::string quote(View s) {
    return "\"" + std::string(s.substr(0, 256)) + (s.size() > 256 ? "...\"" : "\"");
}

inline bool content_type(View t) {
    return t == xhtml || t == svg;
}

inline bool font_type(View t) {
    return t.starts_with("font/") || t.starts_with("application/x-font-") ||
           one_of(t, "application/vnd.ms-opentype", "application/font-sfnt", "application/font-woff");
}

size_t utf8_prefix(View s);

inline bool utf8(View s) {
    return utf8_prefix(s) == s.size();
}

void normalize_path(std::string& s);
std::string clean_utf8(View s);

enum class Severity : unsigned char { fatal, error, warning, review };
const char* name(Severity s);

struct Pos {
    u32 line = 0, column = 0;
};

struct Issue {
    Severity severity;
    const char* code; // literals only
    std::string path, text;
    Pos pos;
    std::string target, fragment, suggestion, excerpt;
};

struct Guidance {
    const char* help = "";
    const char* reference = "";
};

Guidance guidance(View code);

struct Stop {
    const char* code;
    const char* reason;
    std::string path{};
    Severity severity = Severity::fatal;
    Pos pos{};

    // Add context outside the parser callbacks, where allocation can throw safely.
    void locate(View file, Pos at = {}) {
        if (path.empty()) {
            path.assign(file.substr(0, 1024));
            pos = at;
        }
    }
};

[[noreturn]] inline void limit(const char* what, View path = {}, Pos pos = {}) {
    throw Stop{"LINT-001", what, std::string(path.substr(0, 1024)), Severity::fatal, pos};
}

struct Log {
    std::vector<Issue> issues;
    std::array<u64, 4> totals{};
    u64 accessibility_errors = 0, accessibility_warnings = 0;
    bool truncated = false, accessibility = false;
    Issue* add(Severity s, const char* code, View path, Pos pos, View message);
    void stopped(const Stop& stop);
    void take_issues(Log& other);

  private:
    // Scan each occupied slot at most once per replaceable severity.
    std::array<size_t, 3> before{max_issues, max_issues, max_issues};
    Issue* sample(Severity severity);
};

struct Context {
    Log& log;
    View path;

    Issue* err(const char* code, View message, Pos pos = {}) const {
        return log.add(Severity::error, code, path, pos, message);
    }

    void warn(const char* code, View message, Pos pos = {}) const {
        log.add(Severity::warning, code, path, pos, message);
    }

    void review(const char* code, View message, Pos pos = {}) const {
        log.add(Severity::review, code, path, pos, message);
    }

    void fatal(const char* code, View message, Pos pos = {}) const {
        log.add(Severity::fatal, code, path, pos, message);
    }
};

// The adjacency list belongs to the returned report, never to a cache entry.
// Map nodes keep stable addresses across rehashes. Store each path just once.
struct Dependencies {
    Map<u32> names;
    std::vector<const std::string*> paths;
    std::vector<std::pair<u32, u32>> links;
    size_t bytes = 0;
    bool truncated = false;
    u32 intern(View name);
    void add(View from, View to);
    void finish();
};

enum class Check : unsigned char {
    archive,
    container,
    package,
    documents,
    stylesheets,
    media,
    references,
    accessibility,
    count
};

// A group can run across several renditions. A later success never clears
// an earlier failure. If execution unwinds, open groups remain partial.
class Coverage {
    enum class State : unsigned char { skipped, running, complete, partial, disabled, not_applicable };
    std::array<State, size_t(Check::count)> states{};

    State& at(Check check) { return states[size_t(check)]; }

  public:
    u32 remote = 0, obfuscated = 0;

    void configure(bool loose, bool audit) {
        if (loose) at(Check::archive) = State::not_applicable;
        if (!audit) at(Check::accessibility) = State::disabled;
    }

    void start(Check check) {
        if (at(check) == State::skipped) at(check) = State::running;
    }

    void interrupt(Check check) {
        // Deferred checks can discover that an earlier group missed a resource.
        if (at(check) == State::running || at(check) == State::complete) at(check) = State::partial;
    }

    void finish(Check check) {
        if (at(check) == State::running) at(check) = State::complete;
    }

    void finish_book();
    bool complete() const;
    const char* lookup(View name) const;
    void append(std::string& out, int status, bool finished) const;

  private:
    const char* label(size_t index) const;
};

struct Report : Log {
    Coverage coverage;
    bool failure = false, excerpts = false;
    const char* loose_input = nullptr;
    std::unique_ptr<Dependencies> dependencies;

    void link(View source, View target) {
        if (dependencies) dependencies->add(source, target);
    }

    u32 cache_hits = 0;
    std::string serialized;
    int status() const;

    bool complete() const { return !failure && !totals[size_t(Severity::fatal)] && coverage.complete(); }

    const char* json();
};

// Bound retained metadata independently of compressed and uncompressed byte limits.
struct Budget {
    size_t records = 0, bytes = 0;

    bool fits(const Budget& cost) const {
        return cost.records <= max_records - records && cost.bytes <= 48 * MiB - bytes;
    }

    void charge(size_t n, size_t count = 1) {
        if (!fits({count, n})) limit("Too many identifiers, references or metadata values.");
        records += count;
        bytes += n;
    }
};
} // namespace lint
