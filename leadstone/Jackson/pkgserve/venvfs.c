#include "dombuild/service_internal.h"
#include <string.h>
int dbld_fetch_env(dbld_store *s, const char *env, const char *destination) {
    char root[4096];
    if (dbld_env_root(s, env, root, sizeof root)) return -1;
    return dbld_snapshot(s, root, destination);
}
