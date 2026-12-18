#include "book.hpp"
#include <utf8proc.h>

namespace lint {
namespace {
bool identifier(char c) {
    return alpha(c) || digit(c) || c == '-' || c == '_' || static_cast<unsigned char>(c) >= 128;
}

void append(std::string& out, int code) {
    utf8proc_uint8_t buf[4];
    if (!code || !utf8proc_codepoint_valid(code)) code = 0xfffd;
    auto n = utf8proc_encode_char(code, buf);
    out.append(reinterpret_cast<const char*>(buf), size_t(n));
}

std::string from_utf16(View s, bool le) {
    std::string result;
    auto word = [=](size_t i) {
        return int(static_cast<unsigned char>(s[i + !le])) |
               (int(static_cast<unsigned char>(s[i + le])) << 8);
    };
    for (size_t i = 2; i + 1 < s.size(); i += 2) {
        int ch = word(i);
        if (ch >= 0xd800 && ch <= 0xdbff && i + 3 < s.size()) {
            int lo = word(i + 2);
            if (lo >= 0xdc00 && lo <= 0xdfff) {
                ch = 0x10000 + ((ch - 0xd800) << 10) + lo - 0xdc00;
                i += 2;
            }
        }
        append(result, ch);
    }
    return result;
}

struct Block {
    bool declarations = false, font = false, content = false;
    Pos opening;
};

class Css : public Context {
    Summary& doc;
    View s;
    size_t i = 0;
    Pos at;

    char peek(size_t ahead = 0) const { return i + ahead < s.size() ? s[i + ahead] : '\0'; }

    char next() {
        char c = s[i++];
        if (c == '\n' || c == '\r' || c == '\f') {
            if (c != '\n' || i < 2 || s[i - 2] != '\r') ++at.line;
            at.column = 1;
        } else if ((static_cast<unsigned char>(c) & 0xc0) != 0x80)
            ++at.column;
        return c;
    }

    void whitespace() {
        while (space(peek())) next();
    }

    void syntax(View message, Pos p) { err("CSS-008", message, p); }

    void escape(std::string& out) {
        if (!peek()) {
            syntax("Incomplete escape.", at);
            return;
        }
        if (peek() == '\n' || peek() == '\r' || peek() == '\f') {
            if (next() == '\r' && peek() == '\n') next();
            return;
        }
        unsigned code = 0, n = 0;
        while (n < 6) {
            char c = lower(peek());
            if (!digit(c) && (c < 'a' || c > 'f')) break;
            code = code * 16 + unsigned(digit(c) ? c - '0' : c - 'a' + 10);
            ++n;
            next();
        }
        if (n) {
            append(out, int(code));
            if (space(peek()) && next() == '\r' && peek() == '\n') next();
        } else
            out += next();
    }

    std::string quoted() {
        auto p = at;
        char end = next();
        std::string out;
        while (i < s.size()) {
            char c = next();
            if (c == end) return out;
            if (c == '\\')
                escape(out);
            else if (c == '\n' || c == '\r' || c == '\f') {
                syntax("Newline in CSS string.", p);
                return out;
            } else
                out += c;
        }
        syntax("Unterminated CSS string.", p);
        return out;
    }

    void comment() {
        auto p = at;
        next();
        next();
        while (i < s.size()) {
            if (next() == '*' && peek() == '/') {
                next();
                return;
            }
        }
        syntax("Unterminated CSS comment.", p);
    }

    void url(Pos p, Role role) {
        next();
        whitespace();
        std::string value;
        if (peek() == '\'' || peek() == '"') {
            value = quoted();
            whitespace();
        } else {
            while (i < s.size() && peek() != ')') {
                if (space(peek())) {
                    whitespace();
                    break;
                }
                char c = next();
                if (c == '\\')
                    escape(value);
                else if (c == '\'' || c == '"' || c == '(')
                    syntax("Unexpected character in URL.", at);
                else
                    value += c;
            }
        }
        if (peek() != ')')
            syntax("Missing closing parenthesis in url().", p);
        else
            next();
        if (value.empty())
            err("CSS-002", "Empty CSS URL.", p);
        else if (!value.starts_with('#') && role != Role::other)
            doc.ref(value, p, role);
    }

  public:
    Css(Summary& summary, View file, View source, Pos start)
        : Context{summary, file}, doc(summary), s(source), at(start) {}

    void parse(bool inline_style) {
        std::array<Block, 129> stack{};
        stack[0].declarations = inline_style;
        size_t depth = 0;
        std::array<char, 128> delimiters{};
        size_t level = 0;
        bool seen = false, colon = false, value = false, directive = false, importing = false,
             bad_name = false;
        View first;
        Pos start = at;
        auto reset = [&] {
            first = {};
            seen = colon = value = directive = importing = bad_name = false;
        };
        auto end = [&] {
            if (!seen) return;
            if (!directive) {
                if (!stack[depth].declarations)
                    syntax("Expected a CSS rule block.", start);
                else if (bad_name)
                    syntax("Invalid CSS property name.", start);
                else if (!colon || (!value && !first.starts_with("--")))
                    syntax("Incomplete CSS declaration.", start);
                else if (doc.v3 && (ieq(first, "direction") || ieq(first, "unicode-bidi")))
                    err("CSS-001", "Use markup to set text direction instead of " + quote(first) + ".",
                        start);
            }
            stack[depth].content = true;
        };
        while (i < s.size()) {
            auto c = peek();
            if (space(c)) {
                whitespace();
                continue;
            }
            if (c == '/' && peek(1) == '*') {
                comment();
                continue;
            }
            if (level == 0 && (c == ';' || c == '}')) {
                end();
                reset();
                if (c == '}') {
                    if (!depth)
                        syntax("Unexpected closing brace.", at);
                    else {
                        if (stack[depth].font && !stack[depth].content)
                            warn("CSS-019", "Empty @font-face rule.", stack[depth].opening);
                        --depth;
                    }
                }
                next();
                continue;
            }
            if (!level && c == '{') {
                if (!seen) syntax("Missing selector before a block.", at);
                if (depth == 128) limit("CSS blocks nested too deeply.");
                bool font = ieq(first, "@font-face");
                bool rules = one_of(first, "@media", "@supports", "@layer", "@container", "@document",
                                    "@keyframes", "@-webkit-keyframes", "@scope", "@starting-style");
                stack[depth].content = true;
                stack[++depth] = {!rules, font, false, at};
                reset();
                next();
                continue;
            }
            bool beginning = !seen;
            if (beginning) {
                start = at;
                seen = true;
                directive = c == '@';
            }
            if (colon) value = true;
            if (c == '\'' || c == '"') {
                auto p = at;
                auto str = quoted();
                if (importing) {
                    if (str.empty())
                        err("CSS-002", "Empty @import.", p);
                    else
                        doc.ref(str, p, Role::import);
                    importing = false;
                }
            } else if (identifier(c) || c == '@' || c == '.' || c == '\\') {
                size_t left = i;
                auto p = at;
                if (c == '@' || c == '.') next();
                while (identifier(peek()) || peek() == '\\') {
                    if (next() == '\\') {
                        std::string ignored;
                        escape(ignored);
                    }
                }
                View word = s.substr(left, i - left);
                if (beginning) {
                    first = word;
                    importing = ieq(word, "@import");
                }
                if (!colon && !directive && stack[depth].declarations &&
                    (!beginning || c == '.' || digit(c) ||
                     (c == '-' && (word.size() == 1 || digit(word[1])))))
                    bad_name = true;
                if (c == '.' && word.size() > 1 && !digit(word[1]) && !stack[depth].declarations) {
                    if (doc.classes.emplace(word.substr(1)).second) doc.cost.charge(word.size());
                }
                if (peek() == '(' && ieq(word, "url")) {
                    url(p, ieq(first, "@namespace") ? Role::other
                           : importing              ? Role::import
                           : stack[depth].font      ? Role::font
                                                    : Role::background);
                    importing = false;
                }
            } else {
                if (c == '(' || c == '[') {
                    if (level == delimiters.size()) limit("CSS functions nested too deeply.");
                    delimiters[level++] = c == '(' ? ')' : ']';
                } else if (c == ')' || c == ']') {
                    if (!level || delimiters[level - 1] != c)
                        syntax("Mismatched CSS delimiter.", at);
                    else
                        --level;
                } else if (c == ':' && !level && !colon) {
                    colon = true;
                    if (beginning && stack[depth].declarations) syntax("Missing property name.", at);
                }
                next();
            }
        }
        end();
        if (level) syntax("Unclosed CSS function or bracket.", at);
        while (depth) {
            syntax("Missing closing brace.", stack[depth].opening);
            --depth;
        }
    }
};
} // namespace

void check_css(Summary& doc, View path, View source, Pos start, bool declarations) {
    Context c{doc, path};
    bool has_bom = source.starts_with("\xff\xfe") || source.starts_with("\xfe\xff") ||
                   source.starts_with("\xef\xbb\xbf");
    std::string converted;
    if (source.starts_with("\xff\xfe") || source.starts_with("\xfe\xff")) {
        c.warn("CSS-003", "Prefer UTF-8 for stylesheets.", start);
        converted = from_utf16(source, source.starts_with("\xff\xfe"));
        source = converted;
    } else if (source.starts_with("\xef\xbb\xbf"))
        source.remove_prefix(3);
    if (!utf8(source)) {
        c.err("CSS-004", "Invalid UTF-8 in stylesheet.", start);
        return;
    }
    if (!has_bom && source.starts_with("@charset \"")) {
        auto t = source.substr(10);
        auto declared = t.substr(0, t.find('"'));
        if (!ieq(declared, "utf-8") && !ieq(declared, "utf-16") && !ieq(declared, "utf-16be") &&
            !ieq(declared, "utf-16le"))
            c.err("CSS-004", "Unsupported stylesheet encoding.", start);
    }
    Css(doc, path, source, start).parse(declarations);
}
} // namespace lint
