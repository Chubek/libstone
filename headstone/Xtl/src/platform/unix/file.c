#include "../../runtime/internal.h"

#include <errno.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

int Xtl_PlatformPathExists(const char *path) {
    struct stat st;
    if (!path || path[0] == '\0') return 0;
    return stat(path, &st) == 0;
}

int Xtl_PlatformPathIsDirectory(const char *path) {
    struct stat st;
    if (!path || path[0] == '\0') return 0;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int Xtl_PlatformPathIsAbsolute(const char *path) {
    return path && path[0] == '/';
}

char *Xtl_PlatformNormalizePath(Xtl_Interp *ip, const char *path) {
    char resolved[PATH_MAX];
    char *copy;
    if (!path || path[0] == '\0') {
        if (ip) Xtl_SetError(ip, "empty path");
        return NULL;
    }
    if (realpath(path, resolved)) {
        copy = dt_strdup(resolved);
    } else if (errno == ENOENT || errno == ENOTDIR || errno == EACCES) {
        copy = dt_strdup(path);
    } else {
        if (ip) Xtl_SetError(ip, "%s: %s", path, strerror(errno));
        return NULL;
    }
    if (!copy && ip) Xtl_SetError(ip, "out of memory");
    return copy;
}
