#include "dombuild/services.h"
/* Acquisition and materialization use the same catalogue and digest checks. */
int dbld_env_fetch_install(dbld_store *s, const char *env, const char *manifest, int offline) {
    dbld_package p;
    if (dbld_fetch(s, manifest, offline, &p)) return -1;
    return dbld_env_install(s, env, p.name, p.version);
}
