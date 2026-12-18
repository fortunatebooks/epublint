#include <epublint/epublint.h>
#include <string_view>

namespace {
struct Advice {
    std::string_view codes;
    const char* text[3];
};

// Keep this separate from the validation path. Only an application that
// requests translated suggestions needs to link the table.
constexpr Advice advice[] = {
#define TIP(ids, de, es, fr) {ids, {de, es, fr}},
#include "tips.inc"
#undef TIP
};
} // namespace

extern "C" const char* epublint_advice(const char* code, const char* language) {
    if (!code || !language) return nullptr;
    std::string_view id{code}, lang{language};
    int index = lang == "de" ? 0 : lang == "es" ? 1 : lang == "fr" ? 2 : -1;
    if (index < 0 || id.empty() || id.find(' ') != id.npos) return nullptr;
    for (const auto& group : advice) {
        auto ids = group.codes;
        for (;;) {
            auto space = ids.find(' ');
            if (ids.substr(0, space) == id) return group.text[index];
            if (space == ids.npos) break;
            ids.remove_prefix(space + 1);
        }
    }
    return nullptr;
}
