#ifndef MULIB_NLP_PROCESS_H
#define MULIB_NLP_PROCESS_H
#include <errno.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;

/* POSIX batch backend. Supply distinct open file descriptors >= 3 for
 * request and response. Caller retains both. Diagnostics inherit stderr.
 * Returns zero on success, otherwise a nonzero spawn, wait or child status. */
static inline int
mulib_nlp_process(char *const argv[], int input, int output)
{
    posix_spawn_file_actions_t actions;
    pid_t pid;
    int status, error;
    if (input < 3 || output < 3 || input == output)
        return EINVAL;
    error = posix_spawn_file_actions_init(&actions);
    if (error) return error;
    error = posix_spawn_file_actions_adddup2(&actions, input, STDIN_FILENO);
    if (!error) error = posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    if (!error) error = posix_spawnp(&pid, argv[0], &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) return error;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return errno;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
#endif
