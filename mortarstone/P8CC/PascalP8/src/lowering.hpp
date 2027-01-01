#pragma once

#include <p8code/p8code.hpp>
#include <shiba30.h>

#include "P8IR.hpp"

namespace pascalp8::detail {

using p8ir::InstructionLocations;
using p8ir::SourceSpan;

p8ir::Module lower(sh_context*);

} // namespace pascalp8::detail
