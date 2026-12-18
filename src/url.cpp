#include "url.hpp"
#include <utf8proc.h>

namespace lint {
namespace {
int hex(char c) {
    if (digit(c)) return c - '0';
    c = lower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool decode(View s, std::string& out, bool path) {
    auto esc = s.find('%');
    if (esc == View::npos) {
        out.assign(s);
        return true;
    }
    out.assign(s.substr(0, esc));
    for (size_t i = esc; i < s.size(); ++i) {
        char ch = s[i];
        if (ch == '%') {
            if (s.size() - i < 3) return false;
            int a = hex(s[i + 1]), b = hex(s[i + 2]);
            if (a < 0 || b < 0) return false;
            ch = char(a * 16 + b);
            if (!ch || (path && (ch == '/' || ch == '\\'))) return false;
            i += 2;
        }
        out += ch;
    }
    return utf8(out);
}

bool digits(View s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), digit);
}

unsigned number(View s) {
    unsigned n = 0;
    for (char x : s) n = n * 10 + unsigned(x - '0');
    return n;
}
} // namespace

Target resolve(Context c, Pos where, View base, View raw, bool v3, bool remote_base) {
    Target result;
    auto invalid = [&](const char* code, View reason) {
        c.err(code, std::string(reason) + " " + quote(raw), where);
        return Target{{}, {}, Scheme::invalid};
    };
    auto s = trim(raw);
    if (s.size() >= 5 && ieq(s.substr(0, 5), "data:")) {
        result.scheme = Scheme::data;
        result.path = s.substr(0, s.find_first_of(",;"));
        return result;
    }
    if (s.size() > max_token) limit("URL exceeds validation limit.", c.path, where);
    if (s.find_first_of("\r\n\t\\") != View::npos || s.find('\0') != View::npos)
        return invalid("RSC-020", "Invalid URL characters in");
    if (s.find(' ') != View::npos) c.err("RSC-020", "URL spaces must be percent-encoded.", where);
    if (s.find_first_of("<>\"{}|^`") != View::npos) return invalid("RSC-020", "Unescaped character in URL");
    auto hash = s.find('#');
    if (hash != View::npos) {
        result.has_hash = true;
        if (s.find_first_of("[]", hash + 1) != View::npos)
            return invalid("RSC-020", "Percent-encode square brackets in the fragment of");
        if (!decode(s.substr(hash + 1), result.fragment, false))
            return invalid("RSC-020", "Malformed fragment escape in");
        s = s.substr(0, hash);
    }
    auto delimiter = s.find_first_of(":/?");
    if (s.starts_with("//") || (delimiter != View::npos && s[delimiter] == ':')) {
        if (!s.starts_with("//")) {
            auto scheme = s.substr(0, delimiter);
            if (scheme.empty() || !alpha(scheme[0]) ||
                !std::all_of(scheme.begin(), scheme.end(), [](char ch) {
                    return alpha(ch) || digit(ch) || ch == '+' || ch == '-' || ch == '.';
                }))
                return invalid("RSC-020", "Malformed URL scheme in");
            if (ieq(scheme, "file")) return invalid("RSC-030", "File URLs are forbidden in EPUB:");
            if (ieq(scheme, "http") || ieq(scheme, "https")) {
                auto host = s.substr(delimiter + 1);
                if (!host.starts_with("//") || host.size() < 3 || host[2] == '/' ||
                    host.substr(2, host.find_first_of("/?", 2) - 2).find(' ') != View::npos)
                    return invalid("RSC-020", "Invalid HTTP URL");
            }
        }
        result.scheme = Scheme::remote;
        result.path = s;
        return result;
    }
    if (remote_base) {
        // No network access. Preserve the external origin so local path and
        // query restrictions are never applied to a web link.
        result.scheme = Scheme::remote;
        auto authority = base.find("//");
        auto root = authority == View::npos ? View::npos : base.find('/', authority + 2);
        auto end = s.starts_with('/') ? root : base.rfind('/');
        result.path = base.substr(0, end);
        if (!s.starts_with('/')) result.path += '/';
        result.path += s;
        return result;
    }
    if (s.find_first_of("[]") != View::npos) return invalid("RSC-020", "Percent-encode square brackets in");
    if (auto q = s.find('?'); q != View::npos) {
        if (v3) c.err("RSC-033", "Relative publication URLs must not contain a query.", where);
        s = s.substr(0, q);
    }
    if (s.empty()) {
        result.path = base;
        return result;
    }
    if (s.starts_with('/')) return invalid("RSC-026", "Absolute path in the container:");
    std::string decoded;
    if (!decode(s, decoded, true)) return invalid("RSC-020", "Invalid percent encoding in");
    auto& dest = result.path;
    dest = base.substr(0, base.rfind('/') + 1);
    // Append components one at a time so an encoded '..' cannot escape the root.
    for (View rest = decoded; !rest.empty();) {
        auto sep = rest.find('/');
        auto part = rest.substr(0, sep);
        if (part == "..") {
            if (dest.empty()) return invalid("RSC-026", "Reference leaves the container:");
            dest.pop_back();
            dest.resize(dest.rfind('/') + 1);
        } else if (part != ".") {
            dest += part;
            if (sep != View::npos) dest += '/';
        }
        if (sep == View::npos) break;
        rest.remove_prefix(sep + 1);
    }
    normalize_path(result.path);
    return result;
}

bool ncname(View s) {
    if (s.empty()) return false;
    bool first = true;
    for (size_t i = 0; i < s.size();) {
        unsigned char ch = s[i];
        if (ch < 128) {
            if (!alpha(ch) && ch != '_' && (first || (!digit(ch) && ch != '.' && ch != '-'))) return false;
            ++i;
        } else {
            utf8proc_int32_t x;
            auto n =
                utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(s.data() + i), s.size() - i, &x);
            if (n < 1) return false;
            if (!((x >= 0xc0 && x <= 0xd6) || (x >= 0xd8 && x <= 0xf6) || (x >= 0xf8 && x <= 0x2ff) ||
                  (x >= 0x370 && x <= 0x37d) || (x >= 0x37f && x <= 0x1fff) || x == 0x200c || x == 0x200d ||
                  (x >= 0x2070 && x <= 0x218f) || (x >= 0x2c00 && x <= 0x2fef) ||
                  (x >= 0x3001 && x <= 0xd7ff) || (x >= 0xf900 && x <= 0xfdcf) ||
                  (x >= 0xfdf0 && x <= 0xfffd) || (x >= 0x10000 && x <= 0xeffff) ||
                  (!first && (x == 0xb7 || (x >= 0x300 && x <= 0x36f) || (x >= 0x203f && x <= 0x2040)))))
                return false;
            i += size_t(n);
        }
        first = false;
    }
    return true;
}

bool language(View s) {
    if (s.empty() || s.size() > 255 || s.ends_with('-')) return false;
    auto first = s.substr(0, s.find('-'));
    if (first.empty() || first.size() > 8 || !std::all_of(first.begin(), first.end(), alpha)) return false;
    bool private_use = ieq(first, "x");
    if (first.size() < 2 && ((!private_use && !ieq(first, "i")) || first.size() == s.size())) return false;
    s.remove_prefix(first.size());
    bool needs = false;
    while (!s.empty()) {
        s.remove_prefix(1);
        auto p = s.substr(0, s.find('-'));
        if (p.empty() || p.size() > 8 ||
            !std::all_of(p.begin(), p.end(), [](char x) { return digit(x) || alpha(x); }))
            return false;
        if (needs && p.size() == 1 && !private_use) return false;
        needs = !private_use && p.size() == 1;
        if (ieq(p, "x")) private_use = true;
        s.remove_prefix(p.size());
    }
    return !needs;
}

bool date_time(View s, bool modified) {
    if (modified && (s.size() != 20 || s.back() != 'Z')) return false;
    if (s.size() < 4 || !digits(s.substr(0, 4))) return false;
    if (s.size() == 4) return !modified;
    if (s.size() < 7 || s[4] != '-' || !digits(s.substr(5, 2))) return false;
    unsigned year = number(s.substr(0, 4)), m = number(s.substr(5, 2));
    if (!m || m > 12) return false;
    if (s.size() == 7) return !modified;
    if (s.size() < 10 || s[7] != '-' || !digits(s.substr(8, 2))) return false;
    constexpr unsigned days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    unsigned day = number(s.substr(8, 2));
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (!day || day > days[m] + unsigned(leap && m == 2)) return false;
    if (s.size() == 10) return true;
    if (s.size() < 16 || s[10] != 'T' || s[13] != ':' || !digits(s.substr(11, 2)) ||
        !digits(s.substr(14, 2)) || number(s.substr(11, 2)) > 23 || number(s.substr(14, 2)) > 59)
        return false;
    s.remove_prefix(16);
    if (s.starts_with(':')) {
        if (s.size() < 3 || !digits(s.substr(1, 2)) || number(s.substr(1, 2)) > 60) return false;
        s.remove_prefix(3);
        if (s.starts_with('.')) {
            s.remove_prefix(1);
            if (s.empty() || !digit(s[0])) return false;
            while (!s.empty() && digit(s[0])) s.remove_prefix(1);
        }
    }
    return s == "Z" ||
           (!modified && (s.empty() || (s.size() == 6 && (s[0] == '+' || s[0] == '-') && s[3] == ':' &&
                                        digits(s.substr(1, 2)) && digits(s.substr(4)) &&
                                        number(s.substr(1, 2)) <= 23 && number(s.substr(4)) <= 59)));
}

bool javascript(View t) {
    return one_of(t, "text/javascript", "application/javascript", "text/ecmascript",
                  "application/ecmascript", "application/x-javascript", "application/x-ecmascript",
                  "text/x-javascript", "text/jscript");
}

bool supported_media(View mime) {
    auto semicolon = mime.find(';');
    auto base = trim(mime.substr(0, semicolon));
    if (base == "audio/mp4" && semicolon != View::npos) {
        auto codec = mime.substr(semicolon + 1);
        return codec.find("mp4a") != View::npos || codec.find("opus") != View::npos ||
               codec.find("aac") != View::npos;
    }
    if (base == "audio/ogg" && semicolon != View::npos) return mime.find("opus") != View::npos;
    return core_media(base);
}

bool core_media(View t) {
    return content_type(t) || font_type(t) || javascript(t) ||
           one_of(t, "image/png", "image/jpeg", "image/gif", "image/webp", "image/avif", "image/jxl",
                  "audio/mpeg", "audio/mp4", "audio/ogg", css, smil, "application/pls+xml");
}
} // namespace lint
