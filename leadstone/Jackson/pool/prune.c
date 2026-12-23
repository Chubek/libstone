#include "dombuild/service_internal.h"
#include <dirent.h>
#include <string.h>
#include <unistd.h>

int dbld_pool_prune(dbld_store *s, int *removed) {
    if (dbld_lock(s)) return -1;
    int rc = dbld_sql(s, "BEGIN IMMEDIATE; DELETE FROM packages WHERE NOT EXISTS"
        "(SELECT 1 FROM env_packages e WHERE e.name=packages.name AND e.version=packages.version);");
    if (removed) *removed = rc ? 0 : sqlite3_changes(s->db);
    if (!rc) rc = dbld_sql(s, "COMMIT");
    if (rc) { dbld_sql(s, "ROLLBACK"); dbld_unlock(s); return -1; }
    char path[4096]; dbld_join(s, path, sizeof path, s->root, "blobs");
    DIR *dir = opendir(path);
    if (!dir) { dbld_unlock(s); return dbld_fail(s, "cannot enumerate blobs"); }
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (strlen(e->d_name) != 71 || strcmp(e->d_name + 64, ".tar.gz")) continue;
        char digest[65]; memcpy(digest, e->d_name, 64); digest[64] = 0;
        sqlite3_stmt *q = NULL;
        if (sqlite3_prepare_v2(s->db, "SELECT 1 FROM packages WHERE digest=?", -1, &q, NULL) != SQLITE_OK) { rc = -1; break; }
        sqlite3_bind_text(q, 1, digest, -1, SQLITE_TRANSIENT);
        int step = sqlite3_step(q);
        if (step == SQLITE_DONE) {
            char blob[4096];
            if (dbld_join(s, blob, sizeof blob, path, e->d_name) || unlink(blob)) rc = -1;
        } else if (step != SQLITE_ROW) rc = -1;
        sqlite3_finalize(q);
    }
    closedir(dir); dbld_unlock(s);
    return rc ? dbld_fail(s, "prune failed") : 0;
}
