#include "semantics.hpp"
#include "url.hpp"
#include <cmath>

namespace lint {
std::optional<double> clock_value(View value) {
    auto s = trim(value);
    if (s.starts_with("npt=")) s.remove_prefix(4);
    auto original = s;
    double scale = 1, seconds = 0;
    if (s.ends_with("ms")) {
        scale = 0.001;
        s.remove_suffix(2);
    } else if (s.ends_with("min")) {
        scale = 60;
        s.remove_suffix(3);
    } else if (s.ends_with("h")) {
        scale = 3600;
        s.remove_suffix(1);
    } else if (s.ends_with("s"))
        s.remove_suffix(1);
    bool clock = s.find(':') != View::npos;
    if (clock && s.size() != original.size()) return {};
    for (int field = 0; field < 3; ++field) {
        auto n = s.find(':');
        auto part = s.substr(0, n);
        if (part.empty() || part.front() == '.' || part.back() == '.') return {};
        if (clock) {
            auto digits = part.substr(0, part.find('.')).size();
            bool hours = field == 0 && n != View::npos && s.find(':', n + 1) != View::npos;
            if (!hours && (digits != 2 || part.front() > '5')) return {};
        }
        double number = 0, fraction = 0;
        for (char c : part) {
            if (c == '.' && !fraction && n == View::npos)
                fraction = 0.1;
            else if (!digit(c))
                return {};
            else if (fraction) {
                number += (c - '0') * fraction;
                fraction *= 0.1;
            } else
                number = number * 10 + (c - '0');
        }
        if (!std::isfinite(number) || (field && number >= 60)) return {};
        seconds = seconds * 60 + number;
        if (n == View::npos) {
            if (!std::isfinite(seconds * scale)) return {};
            return seconds * scale;
        }
        s.remove_prefix(n + 1);
    }
    return {};
}

namespace {
bool numeric(View s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), digit);
}

bool pair(View s, unsigned min, unsigned max) {
    if (s.size() != 2 || !digit(s[0]) || !digit(s[1])) return false;
    unsigned n = (s[0] - '0') * 10u + (s[1] - '0');
    return n >= min && n <= max;
}

bool time_of_day(View clock, bool allow_zone) {
    if (clock.size() < 5 || clock[2] != ':' || !pair(clock.substr(0, 2), 0, 23) ||
        !pair(clock.substr(3, 2), 0, 59))
        return false;
    clock.remove_prefix(5);
    if (clock.starts_with(':')) {
        if (!pair(clock.substr(1, 2), 0, 59)) return false;
        clock.remove_prefix(3);
        if (clock.starts_with('.')) {
            clock.remove_prefix(1);
            auto fraction = clock.substr(0, clock.find_first_not_of("0123456789"));
            if (fraction.empty() || fraction.size() > 3) return false;
            clock.remove_prefix(fraction.size());
        }
    }
    if (clock.empty()) return true;
    if (!allow_zone) return false;
    if (clock == "Z") return true;
    if (!clock.starts_with('+') && !clock.starts_with('-')) return false;
    clock.remove_prefix(1);
    return (clock.size() == 4 || (clock.size() == 5 && clock[2] == ':')) &&
           pair(clock.substr(0, 2), 0, 23) && pair(clock.substr(clock.size() - 2), 0, 59);
}

bool duration(View s) {
    bool iso = s.starts_with('P'), after_t = false, any = false;
    if (iso) s.remove_prefix(1);
    size_t previous = 0;
    while (!s.empty()) {
        if (iso && !after_t && s.front() == 'T') {
            after_t = true;
            s.remove_prefix(1);
            if (s.empty()) return false;
        }
        size_t n = 0;
        while (n < s.size() && digit(s[n])) ++n;
        if (!n || n == s.size()) return false;
        bool fraction = s[n] == '.';
        if (fraction) {
            auto start = ++n;
            while (n < s.size() && digit(s[n])) ++n;
            if (n == start || n - start > 3 || n == s.size()) return false;
        }
        auto unit = "WDHMS"sv.find(s[n]);
        if (unit == View::npos || (fraction && s[n] != 'S')) return false;
        if (iso && ((unit < 2) == after_t || (any && unit <= previous))) return false;
        previous = unit;
        any = true;
        s.remove_prefix(n + 1);
        if (!iso) s = trim(s);
    }
    return any;
}
} // namespace

bool html_datetime(View value) {
    if (value.empty() || value.size() > max_token) return false;
    if (value.starts_with('P') || value.find_first_of("DHMSW") != View::npos) {
        if (value.size() == 8 && value.substr(4, 2) == "-W" && numeric(value.substr(0, 4)))
            return pair(value.substr(6), 1, 53);
        return duration(trim(value));
    }
    if (value.size() >= 5 && value[2] == ':') return time_of_day(value, false);
    if (value.starts_with("--")) value.remove_prefix(2);
    if (value.size() == 5 && value[2] == '-') return date_time("2000-" + std::string(value), false);
    if (value.size() < 4 || value.substr(0, 4) == "0000") return false;
    if (value.size() <= 10) return date_time(value, false);
    if (value[10] != 'T' && value[10] != ' ') return false;
    return date_time(value.substr(0, 10), false) && time_of_day(value.substr(11), true);
}

bool custom_element(View s) {
    if (s.empty() || s.front() < 'a' || s.front() > 'z' || s.find('-') == View::npos ||
        one_of(s, "annotation-xml", "color-profile", "font-face", "font-face-src", "font-face-uri",
               "font-face-format", "font-face-name", "missing-glyph"))
        return false;
    return std::none_of(s.begin(), s.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

bool reserved_namespace(View uri) {
    auto start = uri.find("://");
    if (start == View::npos) return false;
    auto authority = uri.substr(start + 3);
    auto domain = lowercase(authority.substr(0, authority.find_first_of(":/?#")));
    return domain == "w3.org" || domain.ends_with(".w3.org") || domain == "idpf.org" ||
           domain.ends_with(".idpf.org");
}

void declare_prefixes(Context c, Pos at, View declarations, Set& prefixes) {
    View name;
    words(declarations, [&](View word) {
        if (name.empty()) {
            if (word.size() < 2 || !word.ends_with(':')) {
                c.err("OPF-004c", "Expected a vocabulary prefix followed by a colon.", at);
                return;
            }
            name = word.substr(0, word.size() - 1);
            if (name == "_")
                c.err("OPF-007a", "The underscore prefix is reserved.", at);
            else if (!ncname(name))
                c.err("OPF-004b", "Invalid vocabulary prefix.", at);
        } else {
            if (word.find(':') == View::npos) c.err("OPF-006", "Expected an absolute vocabulary URL.", at);
            if (one_of(name, "msv", "prism", "xsd"))
                c.warn("OPF-086c", "Deprecated vocabulary prefix.", at);
            if (prefixes.size() >= 1024 || name.size() > max_token)
                limit("Too many or oversized vocabulary prefixes.");
            prefixes.emplace(name);
            name = {};
        }
    });
    if (!name.empty()) c.err("OPF-005", "Missing vocabulary URL.", at);
}

void check_semantic_prefix(Context c, Pos at, View term, const Set& prefixes) {
    auto colon = term.find(':');
    if (colon == View::npos) return;
    auto name = term.substr(0, colon);
    if (!prefixes.contains(name) && !one_of(name, "z3998", "se", "edu", "a11y", "dcterms", "schema", "marc",
                                            "media", "rendition", "onix", "msv", "prism", "xsd"))
        c.err("OPF-028", "Undefined vocabulary prefix " + quote(name) + ".", at);
}
} // namespace lint
