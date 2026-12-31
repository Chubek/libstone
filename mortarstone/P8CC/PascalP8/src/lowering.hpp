#pragma once

#include <p8code/p8code.hpp>
#include <shiba30.h>

#include <map>
#include <tuple>

namespace pascalp8::detail {

struct SourceSpan {
    std::size_t begin, end; // Half-open byte offsets in the current Shiba30 source.
};

using InstructionLocations =
    std::map<std::tuple<p8code::Id, p8code::Id, p8code::Id>, SourceSpan>;

p8code::Module lower(sh_context*);
p8code::Module lower(sh_context*, InstructionLocations&);

} // namespace pascalp8::detail
