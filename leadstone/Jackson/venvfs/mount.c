#include "dombuild/service_internal.h"
int dbld_env_mount(dbld_store *s, const char *env, const char *mountpoint) {
    char root[4096];
    if (dbld_env_root(s, env, root, sizeof root)) return -1;
    return dbld_fuse_mount(s, root, mountpoint);
}
