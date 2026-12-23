#include "dombuild/service_internal.h"
#include <unistd.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <errno.h>

int dbld_env_exec_backend(dbld_store *, const char *, const char *, char *const[]);
int dbld_env_exec(dbld_store *s, const char *env, char *const argv[]) {
    char root[4096], path[8192];
    if (!argv || !argv[0]) return dbld_fail(s, "environment exec requires a command");
    if (dbld_env_root(s, env, root, sizeof root)) return -1;
    int backend = dbld_env_exec_backend(s, env, root, argv);
    if (backend != -2) return backend;
    const char *old = getenv("PATH");
    int n = snprintf(path, sizeof path, "%s/bin:%s", root, old ? old : "/usr/bin:/bin");
    if (n < 0 || (size_t)n >= sizeof path) return dbld_fail(s, "environment PATH too long");
    pid_t pid = fork();
    if (pid < 0) return dbld_fail(s, "fork environment command failed");
    if (!pid) {
        setenv("PATH", path, 1); setenv("DOMBUILD_ENV", env, 1); setenv("VENVFS_ROOT", root, 1);
        execvp(argv[0], argv); _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return dbld_fail(s, "wait environment command failed");
    return WIFEXITED(status) && !WEXITSTATUS(status) ? 0 : dbld_fail(s, "environment command failed (%d)", WIFEXITED(status) ? WEXITSTATUS(status) : 128);
}
