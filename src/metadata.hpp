#pragma once
#include "common.hpp"

namespace lint {
// A refinement can precede the metadata it describes. Remember the kind of
// each addressable property, then check all restrictions after the package closes.
struct Metadata {
    struct Pending {
        std::string target;
        Pos at;
        u32 rule;
    };

    Map<std::string> kinds;
    std::vector<Pending> pending;
    u32 singles = 0;
    bool accessibility = false;
    void property(Context c, View name, std::optional<View> refinement, View value, Pos at);
    void finish(Context c) const;
};

bool marc_role(View code);
bool accessibility_term(View term);
} // namespace lint
