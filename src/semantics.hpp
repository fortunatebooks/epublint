#pragma once
#include "common.hpp"

namespace lint {
// HTML time values and package dates have different grammars.
bool html_datetime(View value);
bool custom_element(View name);
bool reserved_namespace(View uri);
void declare_prefixes(Context c, Pos at, View declarations, Set& prefixes);
void check_semantic_prefix(Context c, Pos at, View term, const Set& prefixes);
} // namespace lint
