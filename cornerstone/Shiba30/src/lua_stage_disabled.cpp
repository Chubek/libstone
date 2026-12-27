#include "shiba30_lua.h"

int sh_lua_stage(sh_context *c, sh_phase, const char *) {
    return sh_fail(c, "Lua adapter unavailable in this build");
}
