#pragma once
#include "common.hpp"

namespace lint {
enum class Scheme : unsigned char { local, remote, data, invalid };

struct Target {
    std::string path, fragment;
    Scheme scheme = Scheme::local;
    bool has_hash = false;

    bool local() const { return scheme == Scheme::local; }
};

Target resolve(Context c, Pos where, View base, View raw, bool v3 = true, bool remote_base = false);
bool ncname(View s);
bool language(View s);
bool date_time(View value, bool modified);
bool supported_media(View mime);
bool core_media(View mime);
bool javascript(View mime);
} // namespace lint
