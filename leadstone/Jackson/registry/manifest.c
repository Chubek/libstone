#include "dombuild/service_internal.h"
#include <stdlib.h>

int dbld_registry_manifest(dbld_store *s, const char *name, const char *version, char **out) {
    dbld_package p;
    if (dbld_pool_get(s, name, version, &p)) return -1;
    size_t length = 0;
    FILE *stream = open_memstream(out, &length);
    if (!stream) return dbld_fail(s, "cannot allocate manifest response");
    fprintf(stream, "name=%s\nversion=%s\nsource=%s\nsha256=%s\n", p.name, p.version, p.source, p.sha256);
    if (fclose(stream)) { free(*out); *out = NULL; return -1; }
    return 0;
}
