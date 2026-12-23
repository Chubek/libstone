#include "dombuild/service_internal.h"
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>

int dbld_env_create(dbld_store *s, const char *env) {
    return dbld_env_create_ex(s, env, "rootfs");
}

int dbld_env_create_ex(dbld_store *s, const char *env, const char *backend) {
    if (!backend || !*backend) backend = "rootfs";
    if (dbld_env_check_path(s, env)) return -1;
    if (dbld_env_valid_backend(backend)) return dbld_fail(s, "unknown backend '%s' (expected rootfs, lxc, qemu)", backend);
    if (dbld_lock(s)) return -1;
    char rel[256], path[4096]; snprintf(rel, sizeof rel, "envs/%s", env);
    int rc = dbld_join(s, path, sizeof path, s->root, rel);
    if (!rc && mkdir(path, 0755)) rc = dbld_fail(s, "environment already exists or cannot be created: %s", env);
    int created = !rc;
    char root[4096];
    if (!rc) rc = dbld_join(s, root, sizeof root, path, "root/packages");
    if (!rc && dbld_mkdirs(root)) rc = dbld_fail(s, "cannot create environment root");
    /* Persist the requested isolation backend beside the rootfs so that
     * container tooling can locate it without opening the catalogue. */
    if (!rc) {
        char hint[4096];
        if (dbld_join(s, hint, sizeof hint, path, "backend")) rc = -1;
        else {
            FILE *out = fopen(hint, "w");
            if (!out) rc = dbld_fail(s, "cannot record environment backend");
            else { rc = fprintf(out, "%s\n", backend) < 0 ? dbld_fail(s, "cannot record environment backend") : 0; if (fclose(out)) rc = dbld_fail(s, "cannot record environment backend"); }
        }
    }
    sqlite3_stmt *q = NULL;
    if (!rc && sqlite3_prepare_v2(s->db, "INSERT INTO environments(name,backend) VALUES(?,?)", -1, &q, NULL) != SQLITE_OK) rc = -1;
    if (!rc) {
        sqlite3_bind_text(q, 1, env, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, backend, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(q) != SQLITE_DONE) rc = dbld_fail(s, "environment catalogue insert failed");
    }
    sqlite3_finalize(q);
    if (rc && created) dbld_remove_tree(path);
    dbld_unlock(s); return rc;
}
