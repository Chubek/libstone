#pragma once

#include "ArchML.hpp"

namespace sandstone::archml {
Node read_scheme(std::string_view text, const std::string &source);
Node eval_scheme(std::string_view text, const std::string &source);
}
