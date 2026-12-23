#include "dombuild/service_internal.h"
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

/* Export immediate entries; collisions are errors and rollback only removes
 * links owned by the current package. Packages remain private under packages/. */
static int exports(dbld_store *s, const char *root, const char *name, int remove_links) {
    const char *dirs[] = {"bin", "lib", "include", "share"};
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; ++i) {
        char rel[512], source[4096], destination[4096];
        snprintf(rel, sizeof rel, "packages/%s/%s", name, dirs[i]);
        if (dbld_join(s, source, sizeof source, root, rel) || dbld_join(s, destination, sizeof destination, root, dirs[i])) return -1;
        DIR *dir = opendir(source);
        if (!dir) continue;
        if (!remove_links && dbld_mkdirs(destination)) { closedir(dir); return dbld_fail(s, "cannot create export directory"); }
        struct dirent *e; int rc = 0;
        while ((e = readdir(dir))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char path[4096], target[1024];
            if (dbld_join(s, path, sizeof path, destination, e->d_name)) { rc = -1; break; }
            int needed = snprintf(target, sizeof target, "../packages/%s/%s/%s", name, dirs[i], e->d_name);
            if (needed < 0 || (size_t)needed >= sizeof target) { rc = dbld_fail(s, "environment export name too long"); break; }
            if (remove_links) {
                char existing[1024]; ssize_t n = readlink(path, existing, sizeof existing - 1);
                if (n >= 0) { existing[n] = 0; if (!strcmp(existing, target)) unlink(path); }
            } else if (symlink(target, path)) { rc = dbld_fail(s, "environment export collision: %s/%s", dirs[i], e->d_name); break; }
        }
        closedir(dir);
        if (rc) return rc;
    }
    return 0;
}
int dbld_env_install(dbld_store *s, const char *env, const char *name, const char *version) {
    char root[4096]; dbld_package p;
    if (dbld_env_root(s, env, root, sizeof root) || dbld_pool_get(s, name, version, &p) || dbld_lock(s)) return -1;
    char rel[256], final[4096], stage[4096]; snprintf(rel, sizeof rel, "packages/%s", p.name);
    int rc = dbld_join(s, final, sizeof final, root, rel);
    if (!rc && !access(final, F_OK)) rc = dbld_fail(s, "package already installed: %s", name);
    if (!rc) rc = dbld_join(s, stage, sizeof stage, root, ".install-XXXXXX");
    int staged = 0, published = 0;
    if (!rc) {
        if (!mkdtemp(stage)) rc = dbld_fail(s, "cannot create install staging directory");
        else staged = 1;
    }
    if (!rc) rc = dbld_env_cached(s, &p, stage);
    if (!rc) {
        if (rename(stage, final)) rc = dbld_fail(s, "cannot publish installed package");
        else { published = 1; staged = 0; }
    }
    if (!rc) rc = exports(s, root, p.name, 0);
    if (!rc) rc = dbld_env_index(s, env, &p);
    if (rc && published) { exports(s, root, p.name, 1); dbld_remove_tree(final); }
    if (staged) dbld_remove_tree(stage);
    dbld_unlock(s);
    if (!rc) dbld_env_notify(env);
    return rc;
}
