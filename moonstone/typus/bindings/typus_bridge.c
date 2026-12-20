#define _POSIX_C_SOURCE 200809L
#include "typus_bridge.h"

#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define OUTPUT_LIMIT (4 * 1024 * 1024)
static _Thread_local char *output;
static _Thread_local const char *fallback = "";

const char *typus_output(void) { return output ? output : fallback; }

static int fail(const char *message) {
    free(output);
    output = NULL;
    fallback = message;
    return -1;
}

int typus_run(const char *script, const char *command, const char *book,
              const char *arg1, const char *arg2) {
    int nargs, pipes[2], status, rc, failed = 0;
    size_t used = 0, capacity = 4096;
    pid_t pid, waited;
    posix_spawn_file_actions_t actions;
    char *argv[7];
    char buffer[4096];
    ssize_t n;

    free(output);
    output = NULL;
    fallback = "";
    if (!script || !*script || !command || !book || !*book || !arg1 || !arg2)
        return fail("invalid argument");
    if (!strcmp(command, "check") || !strcmp(command, "emit") || !strcmp(command, "typemap") ||
        !strcmp(command, "audit") || !strcmp(command, "document"))
        nargs = 0;
    else if (!strcmp(command, "normalize") || !strcmp(command, "infer") ||
             !strcmp(command, "derive") || !strcmp(command, "typed-ir"))
        nargs = 1;
    else if (!strcmp(command, "verify") || !strcmp(command, "subtype"))
        nargs = 2;
    else
        return fail("unsupported command");
    if ((nargs < 1 && *arg1) || (nargs < 2 && *arg2) ||
        (nargs >= 1 && !*arg1) || (nargs >= 2 && !*arg2))
        return fail("invalid command arguments");
    output = malloc(capacity);
    if (!output) return fail("out of memory");
    output[0] = '\0';
    if (pipe(pipes) != 0) return fail("pipe failed");
    /* A host may have closed a standard descriptor before calling us. */
    for (int i = 0; i < 2; ++i) {
        if (pipes[i] < 3) {
            int fd = fcntl(pipes[i], F_DUPFD_CLOEXEC, 3);
            if (fd < 0) {
                close(pipes[0]); close(pipes[1]);
                return fail("pipe setup failed");
            }
            close(pipes[i]);
            pipes[i] = fd;
        }
    }
    rc = posix_spawn_file_actions_init(&actions);
    if (rc) {
        close(pipes[0]); close(pipes[1]);
        return fail("spawn setup failed");
    }
    rc = posix_spawn_file_actions_adddup2(&actions, pipes[1], STDOUT_FILENO);
    if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, pipes[1], STDERR_FILENO);
    if (!rc) rc = posix_spawn_file_actions_addclose(&actions, pipes[0]);
    if (!rc && pipes[1] != STDOUT_FILENO && pipes[1] != STDERR_FILENO)
        rc = posix_spawn_file_actions_addclose(&actions, pipes[1]);
    argv[0] = "python3"; argv[1] = (char *)script; argv[2] = (char *)command;
    argv[3] = (char *)book; argv[4] = (char *)arg1; argv[5] = (char *)arg2;
    argv[4 + nargs] = NULL;
    if (!rc) rc = posix_spawnp(&pid, "python3", &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(pipes[1]);
    if (rc) { close(pipes[0]); return fail("could not start python3"); }
    while ((n = read(pipes[0], buffer, sizeof buffer)) != 0) {
        if (n < 0) { if (errno == EINTR) continue; failed = 1; break; }
        if (failed) continue;
        if ((size_t)n > OUTPUT_LIMIT - used) { failed = 1; continue; }
        if (used + (size_t)n + 1 > capacity) {
            size_t needed = used + (size_t)n + 1;
            char *p = realloc(output, needed);
            if (!p) { failed = 1; continue; }
            output = p;
            capacity = needed;
        }
        memcpy(output + used, buffer, (size_t)n);
        used += (size_t)n;
        output[used] = '\0';
    }
    close(pipes[0]);
    do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited < 0) return fail("wait failed");
    if (failed) return fail("output read failed or exceeded 4 MiB");
    if (!WIFEXITED(status)) return fail("process terminated by signal");
    return WEXITSTATUS(status);
}
