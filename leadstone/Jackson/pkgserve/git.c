/* git.c - registry fetch of `git+URL#revision` manifest sources.
 *
 * The transport lives in git/gitbackend.c so the registry, the composed
 * project's acquisition and the `dombuild git` command all agree on one
 * implementation (vendored libgit2 by default, git(1) when opted out). */

#include "dombuild/service_internal.h"
#include "dombuild/gitbackend.h"

int dbld_git_checkout(dbld_store *s, const char *url, const char *revision, const char *destination) {
    if (!url || !*url || url[0] == '-' || !revision || !*revision || revision[0] == '-')
        return dbld_fail(s, "git source requires URL and revision");
    char error[1024];
    if (dbld_git_fetch(url, revision, destination, 0, 1, NULL, 0, error, sizeof error))
        return dbld_fail(s, "%s", error);
    return 0;
}
