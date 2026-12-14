#define _POSIX_C_SOURCE 200809L
#include "tcl.h"
#include "xtl_tcl_environment.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Process-wide executable name. As with Tcl, calls should be made before
 * changing directory and before starting other threads. */
static char *executableName;

static char *join_path(const char *dir, size_t dirLen, const char *name) {
    size_t nameLen = strlen(name);
    if (dirLen > SIZE_MAX - nameLen - 2) return NULL;
    char *result = malloc(dirLen + nameLen + 2);
    if (!result) return NULL;
    memcpy(result, dir, dirLen);
    if (dirLen && dir[dirLen - 1] != '/') result[dirLen++] = '/';
    memcpy(result + dirLen, name, nameLen + 1);
    return result;
}

static char *current_dir(void) {
    size_t size = 256;
    for (;;) {
        char *buf = malloc(size);
        if (!buf) return NULL;
        if (getcwd(buf, size)) return buf;
        int error = errno;
        free(buf);
        if (error != ERANGE || size > SIZE_MAX / 2) {
            errno = error;
            return NULL;
        }
        size *= 2;
    }
}

const char *Tcl_FindExecutable(const char *argv0) {
    if (!argv0) return TCL_PATCH_LEVEL;
    char *candidate = NULL;
    if (strchr(argv0, '/')) {
        candidate = strdup(argv0);
    } else {
        const char *p = getenv("PATH");
        if (!p) p = ":/bin:/usr/bin";
        do {
            const char *end = strchr(p, ':');
            size_t len = end ? (size_t)(end - p) : strlen(p);
            char *path = join_path(p, len, argv0);
            struct stat st;
            if (path && access(path, X_OK) == 0 &&
                stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
                candidate = path;
                break;
            }
            free(path);
            if (!end) break;
            p = end + 1;
        } while (1);
    }
    if (candidate && candidate[0] != '/') {
        char *cwd = current_dir();
        const char *name = candidate;
        if (name[0] == '.' && name[1] == '/') name += 2;
        char *absolute = cwd ? join_path(cwd, strlen(cwd), name) : NULL;
        free(cwd);
        free(candidate);
        candidate = absolute;
    }
    free(executableName);
    executableName = candidate;
    return TCL_PATCH_LEVEL;
}

const char *Tcl_GetNameOfExecutable(void) {
    return executableName;
}

char *Tcl_GetCwd(Tcl_Interp *interp, Tcl_DString *bufferPtr) {
    Tcl_DStringInit(bufferPtr);
    char *cwd = current_dir();
    if (!cwd) {
        int error = errno;
        if (interp) {
            Tcl_ResetResult(interp);
            const char *description = Tcl_PosixError(interp);
            Tcl_AppendResult(interp, "error getting working directory name: ",
                             description, NULL);
        }
        errno = error;
        return NULL;
    }
    char *result = Tcl_DStringAppend(bufferPtr, cwd, -1);
    free(cwd);
    return result;
}

int Tcl_Chdir(const char *dirName) {
    return chdir(dirName);
}

const char *Tcl_GetHostName(void) {
    static _Thread_local char hostname[256];
    if (gethostname(hostname, sizeof(hostname)) != 0) hostname[0] = '\0';
    hostname[sizeof(hostname) - 1] = '\0';
    return hostname;
}

int Tcl_PutEnv(const char *assignment) {
    if (!assignment) return 0;
    const char *equals = strchr(assignment, '=');
    if (!equals || equals == assignment) return 0;
    size_t len = (size_t)(equals - assignment);
    char *name = malloc(len + 1);
    if (!name) return -1;
    memcpy(name, assignment, len);
    name[len] = '\0';
    int result = setenv(name, equals + 1, 1);
    free(name);
    return result;
}

int Tcl_Access(const char *path, int mode) {
    return access(path, mode);
}

int Tcl_Stat(const char *path, struct stat *statPtr) {
    return stat(path, statPtr);
}
