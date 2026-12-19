#pragma once
#include "shiba30.h"
#include <ccamr/vm.hpp>

namespace shiba_lua {
bool bind_preprocessor(ccamr::State &, const sh_context *, ccamr::NativeFn writer);
}
