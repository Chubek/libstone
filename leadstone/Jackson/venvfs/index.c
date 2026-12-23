#include "dombuild/service_internal.h"
int dbld_env_index(dbld_store *s, const char *env, const dbld_package *p) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(s->db, "INSERT INTO env_packages VALUES(?,?,?)", -1, &q, NULL) != SQLITE_OK)
        return dbld_fail(s, "cannot prepare environment index");
    sqlite3_bind_text(q, 1, env, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 2, p->name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 3, p->version, -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(q) == SQLITE_DONE ? 0 : dbld_fail(s, "package already installed in environment");
    sqlite3_finalize(q); return rc;
}
