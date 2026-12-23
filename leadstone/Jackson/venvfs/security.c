#include "dombuild/service_internal.h"
#include <string.h>

int dbld_env_check_path(dbld_store *s, const char *name) {
    return dbld_valid_component(name) && strlen(name) < 128 ? 0 : dbld_fail(s, "invalid environment name");
}
