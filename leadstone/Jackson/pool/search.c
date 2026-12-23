#include "dombuild/service_internal.h"

int dbld_pool_search(dbld_store *s, const char *query, dbld_row_fn fn, void *arg) {
    sqlite3_stmt *q = NULL;
    if (!fn) return dbld_fail(s, "search callback required");
    if (sqlite3_prepare_v2(s->db, "SELECT name,version,source,digest,size FROM packages WHERE instr(name,?)>0 ORDER BY name,version", -1, &q, NULL) != SQLITE_OK)
        return dbld_fail(s, "%s", sqlite3_errmsg(s->db));
    sqlite3_bind_text(q, 1, query ? query : "", -1, SQLITE_TRANSIENT);
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        dbld_package p; dbld_read_row(q, &p);
        if (fn(&p, arg)) { sqlite3_finalize(q); return dbld_fail(s, "search callback failed"); }
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? 0 : dbld_fail(s, "catalogue search failed");
}
