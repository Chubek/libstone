#include "dombuild/service_internal.h"
int dbld_fetch_monorepo(dbld_store *s, const char *path, const char *destination) {
    return dbld_snapshot(s, path, destination);
}
