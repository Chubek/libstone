#include "dombuild/service_internal.h"
#include <stdlib.h>
#include <string.h>

int dbld_registry_search(dbld_store *s, const char *target, char **out) {
    const char *query = strstr(target, "?query=");
    if (strchr(target, '?') && !query) return dbld_fail(s, "unknown registry query");
    return dbld_registry_catalogue(s, query ? query + 7 : "", out);
}
