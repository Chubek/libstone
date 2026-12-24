#pragma once
#include <quoinstone/document.hpp>

namespace quoinstone::document {
bool etex_output(const Options&);
class ScriptJob;
Result compile_etex(std::string_view source, const Options&, const std::string& file, ScriptJob&);
}
