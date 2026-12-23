#include "dombuild/service_internal.h"
int dbld_env_exists(dbld_store *s, const char *env) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(s->db, "SELECT 1 FROM environments WHERE name=?", -1, &q, NULL) != SQLITE_OK)
        return dbld_fail(s, "environment query failed");
    sqlite3_bind_text(q, 1, env, -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(q) == SQLITE_ROW ? 0 : dbld_fail(s, "environment not found: %s", env);
    sqlite3_finalize(q); return rc;
}
