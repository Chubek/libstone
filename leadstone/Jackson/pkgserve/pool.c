#include "dombuild/service_internal.h"
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

int dbld_publish(dbld_store *s, const dbld_package *p, const char *payload, dbld_package *out) {
    dbld_package row = *p;
    struct stat st;
    if (!dbld_valid_component(p->name) || !dbld_valid_component(p->version)) return dbld_fail(s, "invalid package identity");
    if (dbld_sha256(payload, row.sha256) || stat(payload, &st)) return dbld_fail(s, "cannot hash payload");
    if (*p->sha256 && strcmp(p->sha256, row.sha256)) return dbld_fail(s, "SHA-256 mismatch for %s@%s", p->name, p->version);
    row.size = st.st_size;
    if (dbld_lock(s)) return -1;
    dbld_package old;
    if (!dbld_pool_get(s, p->name, p->version, &old)) {
        int rc = strcmp(old.sha256, row.sha256) ? dbld_fail(s, "immutable package conflict: %s@%s", p->name, p->version) : dbld_pool_verify(s, &old);
        if (!rc && out) *out = old;
        dbld_unlock(s); return rc;
    }
    s->error[0] = 0;
    char rel[100]; snprintf(rel, sizeof rel, "blobs/%s.tar.gz", row.sha256);
    int rc = dbld_join(s, row.path, sizeof row.path, s->root, rel);
    if (!rc && link(payload, row.path) && access(row.path, F_OK)) rc = dbld_fail(s, "cannot publish blob");
    if (!rc) rc = dbld_pool_verify(s, &row);
    sqlite3_stmt *q = NULL;
    if (!rc && sqlite3_prepare_v2(s->db, "INSERT INTO packages VALUES(?,?,?,?,?)", -1, &q, NULL) != SQLITE_OK) rc = -1;
    if (!rc) {
        sqlite3_bind_text(q, 1, row.name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, row.version, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 3, row.source, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 4, row.sha256, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 5, row.size);
        if (sqlite3_step(q) != SQLITE_DONE) rc = dbld_fail(s, "%s", sqlite3_errmsg(s->db));
    }
    sqlite3_finalize(q);
    if (!rc && out) *out = row;
    dbld_unlock(s); return rc;
}
int dbld_pool_add(dbld_store *s, const char *name, const char *version, const char *source, dbld_package *out) {
    if (!name || !version || !source || strlen(name) >= 128 || strlen(version) >= 64 || strlen(source) >= 4096)
        return dbld_fail(s, "invalid package arguments");
    dbld_package p = {0};
    strcpy(p.name, name); strcpy(p.version, version); strcpy(p.source, source);
    char tmp[4096];
    if (dbld_temp(s, tmp)) return -1;
    int rc = dbld_snapshot(s, source, tmp);
    if (!rc) rc = dbld_publish(s, &p, tmp, out);
    unlink(tmp); return rc;
}
int dbld_fetch_pool(dbld_store *s, const char *spec, const char *to) {
    char name[128]; const char *at = strchr(spec, '@');
    if (!at || (size_t)(at - spec) >= sizeof name) return dbld_fail(s, "pool source requires name@version");
    memcpy(name, spec, (size_t)(at - spec)); name[at - spec] = 0;
    dbld_package p;
    if (dbld_pool_get(s, name, at + 1, &p) || dbld_pool_verify(s, &p)) return -1;
    return dbld_copy(p.path, to) ? dbld_fail(s, "copy pool payload failed") : 0;
}
