#include "termbox.h"
#include <nng/nng.h>
#include <nng/protocol/reqrep0/req.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <spawn.h>
#include <sys/wait.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <termios.h>
extern char **environ;
static volatile sig_atomic_t child_group;
static void forward(int signal_number) {
    if (child_group > 0) kill(-child_group, signal_number);
}

int tb_run(char *const argv[]) {
    pid_t pid;
    struct termios original;
    int have_tty = tcgetattr(STDIN_FILENO, &original) == 0;
    const int signals[] = {SIGINT, SIGTERM, SIGHUP};
    struct sigaction previous[3], action = {0}, old_ttou;
    action.sa_handler = forward;
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < 3; ++i) sigaction(signals[i], &action, &previous[i]);
    action.sa_handler = SIG_IGN;
    sigaction(SIGTTOU, &action, &old_ttou);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attr, 0);
    int error = posix_spawnp(&pid, argv[0], NULL, &attr, argv, environ);
    posix_spawnattr_destroy(&attr);
    int status = 0, foreground = 0;
    if (error) { fprintf(stderr, "%s: %s\n", argv[0], strerror(error)); goto done; }
    child_group = pid;
    foreground = isatty(STDIN_FILENO) && tcgetpgrp(STDIN_FILENO) == getpgrp();
    if (foreground) tcsetpgrp(STDIN_FILENO, pid);
    for (;;) {
        if (waitpid(pid, &status, WUNTRACED) < 0) {
            if (errno == EINTR) continue;
            error = errno; break;
        }
        if (!WIFSTOPPED(status)) break;
        /* Job control: stop ourselves with the parent's terminal modes, then
         * resume the whole child group exactly as a shell would. kill() is used
         * rather than raise() because raise() is noreturn-annotated, which
         * hides the resume path from static analysis. */
        struct termios suspended;
        int have_suspended = tcgetattr(STDIN_FILENO, &suspended) == 0;
        if (foreground) tcsetpgrp(STDIN_FILENO, getpgrp());
        if (have_tty) tcsetattr(STDIN_FILENO, TCSANOW, &original);
        kill(getpid(), SIGSTOP);
        if (have_suspended) tcsetattr(STDIN_FILENO, TCSANOW, &suspended);
        if (foreground) tcsetpgrp(STDIN_FILENO, pid);
        kill(-pid, SIGCONT);
    }
    if (foreground) tcsetpgrp(STDIN_FILENO, getpgrp());
    if (have_tty) tcsetattr(STDIN_FILENO, TCSANOW, &original);
done:
    child_group = 0;
    sigaction(SIGTTOU, &old_ttou, NULL);
    for (int i = 0; i < 3; ++i) sigaction(signals[i], &previous[i], NULL);
    return error ? 127 : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
int tb_request(const char *url, const char *request, char *reply, size_t capacity) {
    nng_socket socket;
    int rc = nng_req0_open(&socket);
    if (rc) goto error;
    nng_socket_set_ms(socket, NNG_OPT_SENDTIMEO, 1000);
    nng_socket_set_ms(socket, NNG_OPT_RECVTIMEO, 1000);
    nng_socket_set_size(socket, NNG_OPT_RECVMAXSZ, 16384);
    if (!url || strncmp(url, "ipc://", 6) || strlen(request) >= 16384) {
        rc = NNG_EINVAL; goto close;
    }
    if ((rc = nng_dial(socket, url, NULL, 0)) ||
        (rc = nng_send(socket, (void *)request, strlen(request), 0))) goto close;
    char *data = NULL; size_t size = 0;
    rc = nng_recv(socket, &data, &size, NNG_FLAG_ALLOC);
    if (!rc) {
        if (size >= capacity) rc = NNG_EMSGSIZE;
        else { memcpy(reply, data, size); reply[size] = 0; }
        nng_free(data, size);
    }
close:
    nng_close(socket);
error:
    if (rc) snprintf(reply, capacity, "ERR %s", nng_strerror(rc));
    return rc || strncmp(reply, "OK", 2) ? -1 : 0;
}
