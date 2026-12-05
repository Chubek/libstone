#pragma once

#include "aurocks/Compiler.hpp"

namespace aurocks {

// Compile a canonical grammar into a GNU m4 document. Read a target profile
// before the document with m4 -P. No subprocess is started by this API.
Result compile_m4(std::string_view source, const Options& options = {});

} // namespace aurocks
