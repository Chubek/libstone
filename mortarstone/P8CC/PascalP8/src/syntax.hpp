#pragma once

#include <shiba30.h>

namespace pascalp8::detail {

inline constexpr char syntax_language[] = "pascalp8";

// Registers the parser and the catalog entries used by its diagnostics.
bool install_syntax(sh_context*);
int parse_syntax(sh_context*, const sh_request*, void*);

} // namespace pascalp8::detail
