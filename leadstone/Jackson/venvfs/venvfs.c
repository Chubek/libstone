#include "dombuild/service_internal.h"
#include <unistd.h>

int dbld_env_remove(dbld_store *s, const char *env) {
    if (dbld_env_check_path(s, env) || dbld_env_exists(s, env) || dbld_lock(s)) return -1;
    char rel[256], path[4096], tomb[4096]; snprintf(rel, sizeof rel, "envs/%s", env);
    int rc = dbld_join(s, path, sizeof path, s->root, rel);
    if (!rc) rc = dbld_temp(s, tomb);
    if (!rc) {
        unlink(tomb);
        if (rename(path, tomb)) rc = dbld_fail(s, "cannot stage environment removal");
    }
    int moved = !rc;
    sqlite3_stmt *q = NULL;
    if (!rc && sqlite3_prepare_v2(s->db, "DELETE FROM environments WHERE name=?", -1, &q, NULL) != SQLITE_OK) rc = -1;
    if (!rc) {
        sqlite3_bind_text(q, 1, env, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(q) != SQLITE_DONE) rc = dbld_fail(s, "cannot remove environment from catalogue");
    }
    sqlite3_finalize(q);
    if (moved) {
        if (rc) rename(tomb, path);
        else if (dbld_remove_tree(tomb)) rc = dbld_fail(s, "cannot remove environment files");
    }
    dbld_unlock(s); return rc;
}
