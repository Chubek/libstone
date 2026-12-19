#pragma once
#include "shiba30.h"

namespace ccamr {
class State;
}

namespace shiba_lua {
// Installs __shiba30_bindings in the VM globals. The caller supplies the
// lexical lshiba30 alias and keeps context alive for the invocation.
void bind_readonly(ccamr::State &, const sh_context *context);
}
