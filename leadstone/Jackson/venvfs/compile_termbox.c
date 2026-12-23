#include "dombuild/services.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

int dbld_env_compile_termbox(dbld_store *s, const char *env, const char *name,
                           const char *backend, const char *directory) {
    if (!backend) backend = "vm";
    if (!dbld_valid_component(name) || !dbld_valid_component(env) ||
        (strcmp(backend, "vm") && strcmp(backend, "c") && strcmp(backend, "native")))
        return dbld_fail(s, "invalid Termbox name, environment or backend");
    pid_t pid = fork();
    if (pid < 0) return dbld_fail(s, "cannot start termboxctl: %s", strerror(errno));
    if (!pid) {
        execlp("termboxctl", "termboxctl", "compile", env, name, "--store",
               dbld_store_root(s), "--backend", backend, "--directory",
               directory ? directory : "/var/termbox", (char *)0);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return dbld_fail(s, "cannot wait for termboxctl");
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
        return dbld_fail(s, "termboxctl was not found in PATH");
    if (!WIFEXITED(status) || WEXITSTATUS(status))
        return dbld_fail(s, "Termbox compilation failed; check termboxctl diagnostics and PATH");
    return 0;
}
