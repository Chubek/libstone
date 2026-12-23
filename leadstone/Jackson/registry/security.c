#include "dombuild/service_internal.h"
#include <string.h>

int dbld_registry_digest(const char *name) {
    return name && strlen(name) == 71 && strspn(name, "0123456789abcdef") == 64 && !strcmp(name + 64, ".tar.gz");
}
