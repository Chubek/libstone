#include "dombuild/service_internal.h"
int dbld_env_search(dbld_store *s, const char *env, dbld_row_fn fn, void *arg) {
    if (!fn || dbld_env_check_path(s, env) || dbld_env_exists(s, env)) return -1;
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(s->db, "SELECT p.name,p.version,p.source,p.digest,p.size FROM packages p JOIN env_packages e USING(name,version) WHERE e.env=? ORDER BY p.name", -1, &q, NULL) != SQLITE_OK)
        return dbld_fail(s, "environment search failed");
    sqlite3_bind_text(q, 1, env, -1, SQLITE_TRANSIENT);
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        dbld_package p; dbld_read_row(q, &p);
        if (fn(&p, arg)) { sqlite3_finalize(q); return dbld_fail(s, "environment callback failed"); }
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? 0 : dbld_fail(s, "environment search failed");
}
