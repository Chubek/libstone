#include "dombuild/service_internal.h"

int dbld_env_root(dbld_store *s, const char *name, char *out, size_t capacity) {
    if (dbld_env_check_path(s, name) || dbld_env_exists(s, name)) return -1;
    char relative[256]; snprintf(relative, sizeof relative, "envs/%s/root", name);
    return dbld_join(s, out, capacity, s->root, relative);
}
