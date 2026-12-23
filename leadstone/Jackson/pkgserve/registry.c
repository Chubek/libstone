#include "dombuild/service_internal.h"
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

int dbld_fetch_registry(dbld_store *s, const char *url, const char *destination) {
    return dbld_download(s, url, destination);
}
int dbld_fetch(dbld_store *s, const char *manifest, int offline, dbld_package *out) {
    dbld_package p, cached;
    if (dbld_manifest_read(s, manifest, &p)) return -1;
    if (!dbld_pool_get(s, p.name, p.version, &cached)) {
        if (*p.sha256 && strcmp(p.sha256, cached.sha256)) return dbld_fail(s, "cached package conflicts with manifest");
        if (dbld_pool_verify(s, &cached)) return -1;
        if (out) *out = cached;
        return 0;
    }
    s->error[0] = 0;
    int network = !strncmp(p.source, "http://", 7) || !strncmp(p.source, "https://", 8) ||
                  !strncmp(p.source, "ftp://", 6) || !strncmp(p.source, "ftps://", 7) ||
                  !strncmp(p.source, "git+", 4) || !strncmp(p.source, "registry+", 9);
    if (offline && network) return dbld_fail(s, "offline: package is not cached");
    if (network && !*p.sha256) return dbld_fail(s, "network package requires sha256");
    char tmp[4096];
    if (dbld_temp(s, tmp)) return -1;
    int rc;
    if (!strncmp(p.source, "http://", 7) || !strncmp(p.source, "https://", 8)) rc = dbld_download(s, p.source, tmp);
    else if (!strncmp(p.source, "ftp", 3)) rc = dbld_ftp(s, p.source, tmp);
    else if (!strncmp(p.source, "registry+", 9)) rc = dbld_fetch_registry(s, p.source + 9, tmp);
    else if (!strncmp(p.source, "pool:", 5)) rc = dbld_fetch_pool(s, p.source + 5, tmp);
    else if (!strncmp(p.source, "venvfs:", 7)) rc = dbld_fetch_env(s, p.source + 7, tmp);
    else if (!strncmp(p.source, "git+", 4)) {
        char url[4096];
        if (snprintf(url, sizeof url, "%s", p.source + 4) >= (int)sizeof url)
            return dbld_fail(s, "git source too long");
        char *revision = strrchr(url, '#');
        char checkout[4096];
        rc = 0;
        /* tmp is a unique file; use a sibling directory for git. */
        if (snprintf(checkout, sizeof checkout, "%s.git", tmp) >= (int)sizeof checkout)
            rc = dbld_fail(s, "git path too long");
        if (!revision) rc = dbld_fail(s, "git source requires #revision");
        else if (!rc) {
            *revision++ = 0;
            if (!*url || !*revision) rc = dbld_fail(s, "git source requires URL and revision");
            else {
                rc = dbld_git_checkout(s, url, revision, checkout);
                if (!rc) rc = dbld_snapshot(s, checkout, tmp);
                dbld_remove_tree(checkout);
            }
        }
    } else {
        const char *source = p.source;
        if (!strncmp(source, "file:", 5)) source += 5;
        if (!strncmp(source, "monorepo:", 9)) source += 9;
        char local[4096];
        if (*source != '/') {
            char base[4096];
            if (!realpath(manifest, base)) rc = dbld_fail(s, "cannot resolve manifest");
            else {
                *strrchr(base, '/') = 0;
                rc = dbld_join(s, local, sizeof local, base, source);
            }
        } else { snprintf(local, sizeof local, "%s", source); rc = 0; }
        if (!rc) rc = dbld_fetch_monorepo(s, local, tmp);
    }
    if (!rc) rc = dbld_publish(s, &p, tmp, out);
    unlink(tmp); return rc;
}
