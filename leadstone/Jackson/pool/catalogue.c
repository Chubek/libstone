#include "dombuild/service_internal.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>

int dbld_fail(dbld_store *s, const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    if (s) vsnprintf(s->error, sizeof s->error, format, ap);
    va_end(ap);
    return -1;
}
const char *dbld_error(const dbld_store *s) { return s ? s->error : "cannot open DOMBuild store"; }
const char *dbld_store_root(const dbld_store *s) { return s ? s->root : ""; }

int dbld_valid_component(const char *v) {
    if (!v || !*v || !strcmp(v, ".") || !strcmp(v, "..")) return 0;
    for (; *v; ++v)
        if (!((*v >= 'a' && *v <= 'z') || (*v >= 'A' && *v <= 'Z') ||
              (*v >= '0' && *v <= '9') || *v == '-' || *v == '_' || *v == '.' || *v == '+')) return 0;
    return 1;
}
int dbld_join(dbld_store *s, char *out, size_t cap, const char *a, const char *b) {
    int n = snprintf(out, cap, "%s/%s", a, b);
    return n < 0 || (size_t)n >= cap ? dbld_fail(s, "path too long") : 0;
}
int dbld_mkdirs(const char *path) {
    char p[4096];
    if (!path || strlen(path) >= sizeof p) return -1;
    strcpy(p, path);
    for (char *c = p + 1; *c; ++c) {
        if (*c != '/') continue;
        *c = 0;
        if (mkdir(p, 0755) && errno != EEXIST) return -1;
        *c = '/';
    }
    return mkdir(p, 0755) && errno != EEXIST ? -1 : 0;
}
int dbld_copy(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (!in) return -1;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return -1; }
    char buf[65536]; size_t n; int rc = 0;
    while ((n = fread(buf, 1, sizeof buf, in)))
        if (fwrite(buf, 1, n, out) != n) { rc = -1; break; }
    if (ferror(in)) rc = -1;
    if (fclose(out)) rc = -1;
    fclose(in);
    return rc;
}
int dbld_remove_tree(const char *path) {
    struct stat st;
    if (lstat(path, &st)) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlink(path);
    DIR *dir = opendir(path);
    if (!dir) return -1;
    struct dirent *e; int rc = 0;
    while ((e = readdir(dir))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char child[4096];
        if (dbld_join(NULL, child, sizeof child, path, e->d_name) || dbld_remove_tree(child)) { rc = -1; break; }
    }
    closedir(dir);
    return rc ? rc : rmdir(path);
}
int dbld_sql(dbld_store *s, const char *sql) {
    char *err = NULL;
    if (sqlite3_exec(s->db, sql, NULL, NULL, &err) != SQLITE_OK) {
        dbld_fail(s, "catalogue: %s", err ? err : sqlite3_errmsg(s->db));
        sqlite3_free(err); return -1;
    }
    return 0;
}
int dbld_lock(dbld_store *s) { return flock(s->lock_fd, LOCK_EX) ? dbld_fail(s, "store lock: %s", strerror(errno)) : 0; }
void dbld_unlock(dbld_store *s) { flock(s->lock_fd, LOCK_UN); }
int dbld_temp(dbld_store *s, char out[4096]) {
    if (dbld_join(s, out, 4096, s->root, "tmp/payload-XXXXXX")) return -1;
    int fd = mkstemp(out);
    if (fd < 0) return dbld_fail(s, "create temporary payload: %s", strerror(errno));
    close(fd); return 0;
}
int dbld_open(const char *root, dbld_store **out) {
    if (!out) return -1;
    *out = NULL;
    dbld_store *s = calloc(1, sizeof *s);
    if (!s) return -1;
    s->lock_fd = -1;
    if (!root || !*root) {
        root = getenv("DOMBUILD_STORE");
        if (!root || !*root) root = ".dombuild";
    }
    if (dbld_mkdirs(root) || !realpath(root, s->root)) goto fail;
    const char *dirs[] = {"blobs", "tmp", "envs"};
    char path[4096];
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; ++i)
        if (dbld_join(s, path, sizeof path, s->root, dirs[i]) || dbld_mkdirs(path)) goto fail;
    if (dbld_join(s, path, sizeof path, s->root, ".lock")) goto fail;
    s->lock_fd = open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (s->lock_fd < 0) goto fail;
    if (dbld_join(s, path, sizeof path, s->root, "catalogue.sqlite")) goto fail;
    if (sqlite3_open(path, &s->db) != SQLITE_OK) goto fail;
    sqlite3_busy_timeout(s->db, 5000);
    if (dbld_sql(s, "PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON;"
        "CREATE TABLE IF NOT EXISTS packages(name TEXT NOT NULL, version TEXT NOT NULL,"
        "source TEXT NOT NULL, digest TEXT NOT NULL, size INTEGER NOT NULL, PRIMARY KEY(name,version));"
        "CREATE TABLE IF NOT EXISTS environments(name TEXT PRIMARY KEY);"
        "CREATE TABLE IF NOT EXISTS env_packages(env TEXT NOT NULL REFERENCES environments(name) ON DELETE CASCADE,"
        "name TEXT NOT NULL, version TEXT NOT NULL, PRIMARY KEY(env,name),"
        "FOREIGN KEY(name,version) REFERENCES packages(name,version));"
        "PRAGMA user_version=2;")) goto fail;
    /* Regiment migration: environments gain an isolation backend column.
     * ALTER fails on re-open when the column exists; that is expected. */
    dbld_sql(s, "ALTER TABLE environments ADD COLUMN backend TEXT NOT NULL DEFAULT 'rootfs';");
    s->error[0] = 0;
    dbld_sql(s, "UPDATE environments SET backend='rootfs' WHERE backend IS NULL OR backend='';");
    *out = s; return 0;
fail:
    fprintf(stderr, "DOMBuild store: %s\n", *s->error ? s->error : strerror(errno));
    dbld_close(s); return -1;
}
void dbld_close(dbld_store *s) {
    if (!s) return;
    if (s->db) sqlite3_close(s->db);
    if (s->lock_fd >= 0) close(s->lock_fd);
    free(s);
}
void dbld_read_row(sqlite3_stmt *q, dbld_package *p) {
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", sqlite3_column_text(q, 0));
    snprintf(p->version, sizeof p->version, "%s", sqlite3_column_text(q, 1));
    snprintf(p->source, sizeof p->source, "%s", sqlite3_column_text(q, 2));
    snprintf(p->sha256, sizeof p->sha256, "%s", sqlite3_column_text(q, 3));
    p->size = sqlite3_column_int64(q, 4);
}
int dbld_pool_get(dbld_store *s, const char *name, const char *version, dbld_package *p) {
    if (!name || !version || !p) return dbld_fail(s, "package name/version required");
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(s->db, "SELECT name,version,source,digest,size FROM packages WHERE name=? AND version=?", -1, &q, NULL) != SQLITE_OK)
        return dbld_fail(s, "%s", sqlite3_errmsg(s->db));
    sqlite3_bind_text(q, 1, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 2, version, -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        dbld_read_row(q, p);
        char rel[100]; snprintf(rel, sizeof rel, "blobs/%s.tar.gz", p->sha256);
        rc = dbld_join(s, p->path, sizeof p->path, s->root, rel);
    } else rc = dbld_fail(s, "package not found: %s@%s", name, version);
    sqlite3_finalize(q); return rc;
}
