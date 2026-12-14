#include <tcl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../src/interop/event_internal.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

typedef struct {
    int fd;
    int count;
    int mask;
    int replace;
} State;

static void on_file(void *data, int mask) {
    State *state = data;
    state->count++;
    state->mask = mask;
    char byte;
    CHECK(read(state->fd, &byte, 1) == 1);
    if (state->replace) {
        state->replace = 0;
        Tcl_DeleteFileHandler(state->fd);
        Tcl_CreateFileHandler(state->fd, TCL_READABLE, on_file, state);
    } else {
        Tcl_DeleteFileHandler(state->fd);
    }
}

static void on_timer(void *data) { *(int *)data = 1; }

static void observe_file(void *data, int mask) {
    CHECK(mask == TCL_READABLE);
    ++*(int *)data;
}

int main(int argc, char **argv) {
    (void)argc;
    Tcl_FindExecutable(argv[0]);
    int pair[2];
    CHECK(pipe(pair) == 0);
    State state = {.fd = pair[0], .replace = 1};
    Tcl_CreateFileHandler(pair[0], TCL_READABLE, on_file, &state);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT) == 0);
    CHECK(write(pair[1], "ab", 2) == 2);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT) == 1);
    CHECK(state.count == 1 && state.mask == TCL_READABLE);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT) == 1);
    CHECK(state.count == 2);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT) == 0);
    Tcl_DeleteFileHandler(pair[0]);
    int timer = 0;
    Tcl_CreateFileHandler(pair[0], TCL_READABLE, on_file, &state);
    Tcl_CreateTimerHandler(5, on_timer, &timer);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_TIMER_EVENTS) == 1);
    CHECK(timer == 1 && state.count == 2);
    Tcl_CreateFileHandler(pair[0], 0, on_file, &state);
    timer = 0;
    Tcl_CreateTimerHandler(5, on_timer, &timer);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_TIMER_EVENTS) == 1);
    CHECK(timer == 1 && state.count == 2);
    Tcl_DeleteFileHandler(pair[0]);
    int public_calls = 0, private_calls = 0;
    Tcl_CreateFileHandler(pair[0], TCL_READABLE, observe_file, &public_calls);
    Xtl_SetFileWatch(pair[0], &private_calls, TCL_READABLE, observe_file, &private_calls);
    CHECK(write(pair[1], "x", 1) == 1);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT) == 1);
    CHECK(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT) == 1);
    CHECK(public_calls == 1 && private_calls == 1);
    Xtl_ClearFileWatch(pair[0], &private_calls);
    Tcl_DeleteFileHandler(pair[0]);
    CHECK(close(pair[0]) == 0 && close(pair[1]) == 0);
    return EXIT_SUCCESS;
}
