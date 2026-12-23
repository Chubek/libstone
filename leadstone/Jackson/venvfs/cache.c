#include "dombuild/service_internal.h"
int dbld_env_cached(dbld_store *s, const dbld_package *p, const char *root) {
    if (dbld_pool_verify(s, p)) return -1;
    return dbld_extract(s, p->path, root);
}
