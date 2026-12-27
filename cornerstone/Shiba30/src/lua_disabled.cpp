#include "shiba30_lua.h"
#include <cstdio>

int sh_lua(const char *, const sh_script_data *, sh_write, void *, char *error, size_t n) {
    if (error && n) std::snprintf(error, n, "%s", "Lua adapter unavailable in this build");
    return 0;
}
