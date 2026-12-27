#include "shiba30.h"
#include <cstdio>

int sh_tcl(const char *, const sh_script_data *, sh_write, void *, char *error, size_t n) {
    if (error && n) std::snprintf(error, n, "%s", "Tcl adapter unavailable in this build");
    return 0;
}
