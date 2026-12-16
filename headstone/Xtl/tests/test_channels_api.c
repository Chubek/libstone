#define _POSIX_C_SOURCE 200809L
#include "xtl_tcl_channels.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int closed_count;
static Tcl_Channel close_other;
static int driver_close(void *data, Tcl_Interp *ip, int flags) {
    (void)data;
    assert(flags == 0);
    closed_count++;
    if (close_other) {
        Tcl_Channel other = close_other;
        close_other = NULL;
        assert(Tcl_UnregisterChannel(ip, other) == TCL_OK);
    }
    return 0;
}
static const Tcl_ChannelType driver = {
    .typeName = "test",
    .version = TCL_CHANNEL_VERSION_5,
    .close2Proc = driver_close
};

typedef struct {
    int nonblocking, ready, position, closed;
    int watch;
    char bytes[16];
} MockChannel;

static int mock_mode(void *data, int mode) {
    ((MockChannel *)data)->nonblocking = mode == TCL_MODE_NONBLOCKING;
    return 0;
}
static int mock_read(void *data, char *bytes, int length, int *err) {
    MockChannel *m = data;
    if (!m->ready) { *err = EAGAIN; return -1; }
    int n = 3 - m->position;
    if (n > length) n = length;
    memcpy(bytes, "abc" + m->position, (size_t)n);
    m->position += n;
    return n;
}
static int mock_write(void *data, const char *bytes, int length, int *err) {
    MockChannel *m = data;
    if (!m->ready) { *err = EAGAIN; return -1; }
    if (length > (int)sizeof(m->bytes) - m->position)
        length = (int)sizeof(m->bytes) - m->position;
    memcpy(m->bytes + m->position, bytes, (size_t)length);
    m->position += length;
    return length;
}
static int mock_close(void *data, Tcl_Interp *ip, int flags) {
    (void)ip;
    assert(!flags);
    ((MockChannel *)data)->closed++;
    return 0;
}
static void mock_watch(void *data, int mask) { ((MockChannel *)data)->watch = mask; }
static const Tcl_ChannelType mock_driver = {
    .typeName = "mock", .version = TCL_CHANNEL_VERSION_5,
    .inputProc = mock_read, .outputProc = mock_write,
    .close2Proc = mock_close, .blockModeProc = mock_mode, .watchProc = mock_watch
};

typedef struct { Tcl_Channel channel; int calls, close; } HandlerTest;
static void handler_test(void *data, int mask) {
    HandlerTest *state = data;
    assert(mask == TCL_READABLE);
    state->calls++;
    Tcl_DeleteChannelHandler(state->channel, handler_test, state);
    if (state->close) assert(Tcl_Close(NULL, state->channel) == TCL_OK);
}

static void check_reaped(pid_t pid)
{
    const struct timespec delay = {0, 10000000};
    for (int i = 0; i < 500; i++) {
        if (kill(pid, 0) < 0 && errno == ESRCH) return;
        nanosleep(&delay, NULL);
    }
    assert(!"command pipeline child was not reaped");
}

static void test_command_pipeline(void)
{
    Tcl_Interp *ip = Tcl_CreateInterp();
    assert(ip);
    const char *duplex[] = {"/bin/cat"}; /* No trailing NULL required by the API. */
    Tcl_Channel ch = Tcl_OpenCommandChannel(ip, 1, duplex, TCL_STDIN | TCL_STDOUT | TCL_STDERR);
    assert(ch && !Tcl_IsChannelRegistered(ip, ch));
    assert(Tcl_GetChannelMode(ch) == (TCL_READABLE | TCL_WRITABLE));
    void *reader, *writer;
    assert(Tcl_GetChannelHandle(ch, TCL_READABLE, &reader) == TCL_OK);
    assert(Tcl_GetChannelHandle(ch, TCL_WRITABLE, &writer) == TCL_OK && reader != writer);
    assert(fcntl((int)(intptr_t)reader, F_GETFD) & FD_CLOEXEC);
    assert(fcntl((int)(intptr_t)writer, F_GETFD) & FD_CLOEXEC);
    assert(Tcl_Write(ch, "a\0b", 3) == 3 && Tcl_OutputBuffered(ch) == 3);
    assert(Tcl_CloseEx(ip, ch, TCL_CLOSE_WRITE) == TCL_OK);
    assert(Tcl_GetChannelMode(ch) == TCL_READABLE);
    assert(Tcl_GetChannelHandle(ch, TCL_WRITABLE, &writer) == TCL_ERROR);
    assert(Tcl_CloseEx(ip, ch, TCL_CLOSE_WRITE) == TCL_ERROR);
    char buffer[32];
    assert(Tcl_Read(ch, buffer, sizeof(buffer)) == 3 && !memcmp(buffer, "a\0b", 3));
    assert(Tcl_Eof(ch));
    assert(Tcl_Close(ip, ch) == TCL_OK);
    assert(fcntl((int)(intptr_t)reader, F_GETFD) == -1 && errno == EBADF);

    const char *redirected[] = {"/bin/true", ">/dev/null"};
    ch = Tcl_OpenCommandChannel(ip, 2, redirected, TCL_STDOUT);
    assert(ch && Tcl_GetChannelMode(ch) == 0 && Tcl_Close(ip, ch) == TCL_OK);
    assert(!Tcl_OpenCommandChannel(ip, 2, redirected, TCL_STDOUT | TCL_ENFORCE_MODE));
    assert(strstr(Tcl_GetStringResult(ip), "standard output was redirected"));

    const char *stderr_child[] = {"/bin/sh", "-c", "printf 'warning\\n' >&2; exit 9"};
    ch = Tcl_OpenCommandChannel(ip, 3, stderr_child, TCL_STDERR);
    assert(ch && Tcl_Close(ip, ch) == TCL_ERROR);
    assert(!strcmp(Tcl_GetStringResult(ip), "warning\n"));

    /* Close stdin before stdout reaches EOF, so the buffered flush below
     * cannot race the child's cleanup of its input descriptor. */
    const char *no_reader[] = {"/bin/sh", "-c", "exec 0<&-"};
    ch = Tcl_OpenCommandChannel(ip, 3, no_reader, TCL_STDIN | TCL_STDOUT);
    assert(ch && Tcl_Read(ch, buffer, sizeof(buffer)) == 0 && Tcl_Eof(ch));
    assert(Tcl_Write(ch, "buffered", 8) == 8);
    assert(Tcl_CloseEx(ip, ch, TCL_CLOSE_WRITE) == TCL_ERROR && errno == EPIPE);
    assert(Tcl_GetChannelMode(ch) == TCL_READABLE && Tcl_Eof(ch));
    assert(Tcl_Close(ip, ch) == TCL_OK);

    const char *failure[] = {"/bin/sleep", "30", "|", "/xtl-test-nonexistent-program"};
    assert(!Tcl_OpenCommandChannel(ip, 4, failure, TCL_STDOUT));
    assert(errno == ENOENT && strstr(Tcl_GetStringResult(ip), "couldn't execute"));
    int status;
    assert(waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD);

    /* A pending nonblocking write-half close drains the queue before EOF. */
    const char *count_bytes[] = {"/bin/sh", "-c", "sleep 0.1; wc -c"};
    ch = Tcl_OpenCommandChannel(ip, 3, count_bytes, TCL_STDIN | TCL_STDOUT | TCL_STDERR);
    assert(ch && Tcl_SetChannelOption(ip, ch, "-blocking", "0") == TCL_OK);
    char data[4096] = {0};
    for (int i = 0; i < 256; i++) assert(Tcl_Write(ch, data, sizeof(data)) == sizeof(data));
    assert(Tcl_OutputBuffered(ch) > 0);
    assert(Tcl_CloseEx(ip, ch, TCL_CLOSE_WRITE) == TCL_OK);
    assert(Tcl_GetChannelMode(ch) == TCL_READABLE);
    Tcl_Size length = 0;
    const struct timespec delay = {0, 1000000};
    for (int i = 0; i < 5000 && length < (Tcl_Size)sizeof(buffer) - 1 && !Tcl_Eof(ch); i++) {
        Tcl_DoOneEvent(TCL_TIMER_EVENTS | TCL_DONT_WAIT);
        Tcl_Size n = Tcl_Read(ch, buffer + length, sizeof(buffer) - 1 - (size_t)length);
        assert(n >= 0);
        length += n;
        nanosleep(&delay, NULL);
    }
    buffer[length] = '\0';
    assert(Tcl_Eof(ch) && strtol(buffer, NULL, 10) == 1048576);
    assert(Tcl_SetChannelOption(ip, ch, "-blocking", "1") == TCL_OK);
    assert(Tcl_Close(ip, ch) == TCL_OK);

    /* Reaping must not depend on running the interpreter's event loop. */
    assert(Tcl_Eval(ip, "set p [open {| /bin/sh -c {sleep 0.1; exit 7}}]; "
                        "fconfigure $p -blocking 0; set child [lindex [pid $p] 0]; "
                        "close $p; set child") == TCL_OK);
    check_reaped((pid_t)strtol(Tcl_GetStringResult(ip), NULL, 10));

    /* The later child must be reaped even while the first waits for input. */
    assert(Tcl_Eval(ip, "lassign [chan pipe] source sink; "
                        "set p [open |[list /bin/cat <@$source | /bin/true]]; "
                        "lassign [pid $p] first last; fconfigure $p -blocking 0; close $p") == TCL_OK);
    pid_t first = (pid_t)strtol(Tcl_GetVar(ip, "first", TCL_GLOBAL_ONLY), NULL, 10);
    pid_t last = (pid_t)strtol(Tcl_GetVar(ip, "last", TCL_GLOBAL_ONLY), NULL, 10);
    check_reaped(last);
    assert(kill(first, 0) == 0);
    assert(Tcl_Eval(ip, "close $source; close $sink") == TCL_OK);
    check_reaped(first);

    assert(Tcl_Eval(ip, "set p [open {| /bin/cat} r+]; lindex [pid $p] 0") == TCL_OK);
    pid_t pid = (pid_t)strtol(Tcl_GetStringResult(ip), NULL, 10);
    ch = Tcl_GetChannel(ip, Tcl_GetVar(ip, "p", TCL_GLOBAL_ONLY), NULL);
    assert(Tcl_GetChannelHandle(ch, TCL_READABLE, &reader) == TCL_OK);
    assert(Tcl_GetChannelHandle(ch, TCL_WRITABLE, &writer) == TCL_OK);
    Tcl_DeleteInterp(ip);
    assert(fcntl((int)(intptr_t)reader, F_GETFD) == -1 && errno == EBADF);
    assert(fcntl((int)(intptr_t)writer, F_GETFD) == -1 && errno == EBADF);
    check_reaped(pid);
}

int main(void) {
    alarm(20);
    test_command_pipeline();
    char path[] = "/tmp/xtl-channel-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    Tcl_Interp *ip = Tcl_CreateInterp();
    assert(ip);
    Tcl_Channel c = Tcl_OpenFileChannel(ip, path, "w+", 0600);
    assert(c);
    Tcl_RegisterChannel(ip, c);
    char name[64];
    snprintf(name, sizeof(name), "%s", Tcl_GetChannelName(c));
    int mode = 0;
    assert(Tcl_GetChannel(ip, name, &mode) == c);
    assert(mode == (TCL_READABLE | TCL_WRITABLE));
    assert(Tcl_Write(c, "a\0b", 3) == 3);
    assert(Tcl_Tell(c) == 3);
    assert(Tcl_Seek(c, 0, SEEK_SET) == 0);
    char buf[4] = {0};
    assert(Tcl_Read(c, buf, 3) == 3 && !memcmp(buf, "a\0b", 3));
    assert(Tcl_Read(c, buf, 1) == 0 && Tcl_Eof(c));
    assert(Tcl_Tell(c) == 3 && Tcl_Eof(c));
    assert(Tcl_Seek(c, 0, SEEK_SET) == 0 && !Tcl_Eof(c));
    void *stream = NULL;
    assert(Tcl_GetOpenFile(ip, name, 0, 1, &stream) == TCL_OK && stream);
    assert(Tcl_UnregisterChannel(ip, c) == TCL_OK);
    assert(Tcl_GetChannel(ip, name, NULL) == NULL);
    assert(Tcl_OpenFileChannel(ip, path, "invalid", 0600) == NULL);
    Tcl_DeleteInterp(ip);

    /* A shared registration survives deletion of either interpreter. */
    Tcl_Interp *a = Tcl_CreateInterp(), *b = Tcl_CreateInterp();
    assert(a && b);
    c = Tcl_OpenFileChannel(a, path, "r", 0);
    assert(c);
    void *handle = NULL;
    assert(Tcl_GetChannelHandle(c, TCL_READABLE, &handle) == TCL_OK);
    int channel_fd = (int)(intptr_t)handle;
    Tcl_RegisterChannel(a, c);
    Tcl_RegisterChannel(b, c);
    assert(Tcl_IsChannelShared(c));
    Tcl_DeleteInterp(a);
    assert(fcntl(channel_fd, F_GETFD) != -1);
    assert(Tcl_IsChannelRegistered(b, c));
    Tcl_DeleteInterp(b);
    assert(fcntl(channel_fd, F_GETFD) == -1 && errno == EBADF);

    /* A NULL registration remains an independent ownership reference. */
    a = Tcl_CreateInterp();
    c = Tcl_CreateChannel(&driver, "keep", NULL, TCL_READABLE);
    assert(a && c);
    Tcl_RegisterChannel(a, c);
    Tcl_RegisterChannel(NULL, c);
    Tcl_DeleteInterp(a);
    assert(closed_count == 0);
    assert(Tcl_UnregisterChannel(NULL, c) == TCL_OK && closed_count == 1);

    /* Driver close may unregister another channel during interpreter cleanup. */
    a = Tcl_CreateInterp();
    Tcl_Channel first = Tcl_CreateChannel(&driver, "first", NULL, TCL_READABLE);
    Tcl_Channel second = Tcl_CreateChannel(&driver, "second", NULL, TCL_READABLE);
    assert(a && first && second);
    Tcl_RegisterChannel(a, first);
    Tcl_RegisterChannel(a, second);
    close_other = first;
    Tcl_DeleteInterp(a);
    assert(!close_other && closed_count == 3);

    /* The event owns no dangling references when an interpreter closes
     * during a pending transfer. Another registration can still use the
     * pipe with its original blocking flag and without inherited busy state. */
    a = Tcl_CreateInterp();
    b = Tcl_CreateInterp();
    assert(a && b);
    Tcl_Channel input, writer;
    assert(Tcl_CreatePipe(a, &input, &writer, 0) == TCL_OK);
    Tcl_RegisterChannel(b, input);
    Tcl_RegisterChannel(b, writer);
    c = Tcl_OpenFileChannel(a, path, "w", 0);
    assert(c);
    Tcl_RegisterChannel(a, c);
    Tcl_RegisterChannel(b, c);
    char command[200];
    snprintf(command, sizeof(command), "fcopy %s %s -command {error unexpected-callback}",
             Tcl_GetChannelName(input), Tcl_GetChannelName(c));
    assert(Tcl_Eval(a, command) == TCL_OK);
    assert(Tcl_GetChannelHandle(input, TCL_READABLE, &handle) == TCL_OK);
    int input_fd = (int)(intptr_t)handle;
    assert(fcntl(input_fd, F_GETFL) & O_NONBLOCK);
    assert(Tcl_Read(input, buf, 1) == -1 && errno == EBUSY);
    assert(Tcl_Write(c, "x", 1) == -1 && errno == EBUSY);
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS | TCL_DONT_WAIT));
    Tcl_DeleteInterp(a);
    assert((fcntl(input_fd, F_GETFL) & O_NONBLOCK) == 0);
    assert(Tcl_IsChannelRegistered(b, input) && Tcl_IsChannelRegistered(b, c));
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS | TCL_DONT_WAIT) == 0);
    assert(Tcl_Write(writer, "x", 1) == 1 && Tcl_Flush(writer) == TCL_OK);
    assert(Tcl_Read(input, buf, 1) == 1 && buf[0] == 'x');
    assert(Tcl_Write(c, "y", 1) == 1);
    assert(Tcl_UnregisterChannel(b, input) == TCL_OK);
    /* A broken pipe returns EPIPE to the C fallback without terminating the host. */
    assert(Tcl_WriteRaw(writer, "x", 1) == -1 && errno == EPIPE);
    Tcl_DeleteInterp(b);

    /* Closing a nonblocking, backed-up writer removes its name immediately,
     * but queued bytes still reach the peer before the underlying fd closes. */
    a = Tcl_CreateInterp();
    assert(a && Tcl_CreatePipe(a, &input, &writer, 0) == TCL_OK);
    assert(Tcl_SetChannelOption(a, input, "-blocking", "0") == TCL_OK);
    assert(Tcl_SetChannelOption(a, writer, "-blocking", "0") == TCL_OK);
    assert(Tcl_SetChannelOption(a, writer, "-buffering", "none") == TCL_OK);
    assert(Tcl_GetChannelHandle(input, TCL_READABLE, &handle) == TCL_OK);
    input_fd = (int)(intptr_t)handle;
    char filler[4096] = {0};
    size_t queued = 0;
    Tcl_Size wrote;
    while ((wrote = Tcl_WriteRaw(writer, filler, sizeof(filler))) > 0) queued += (size_t)wrote;
    while ((wrote = Tcl_WriteRaw(writer, filler, 1)) > 0) queued += (size_t)wrote;
    assert(queued && wrote < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
    assert(Tcl_Write(writer, "!", 1) == 1 && Tcl_OutputBuffered(writer) == 1);
    snprintf(name, sizeof(name), "%s", Tcl_GetChannelName(writer));
    assert(Tcl_UnregisterChannel(a, writer) == TCL_OK);
    assert(Tcl_GetChannel(a, name, NULL) == NULL);
    while (queued) {
        size_t step = queued < sizeof(filler) ? queued : sizeof(filler);
        ssize_t got = read(input_fd, filler, step);
        assert(got > 0);
        queued -= (size_t)got;
    }
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS));
    assert(Tcl_Read(input, buf, 1) == 1 && buf[0] == '!');
    assert(Tcl_Read(input, buf, 1) == 0 && Tcl_Eof(input));
    Tcl_DeleteInterp(a);

    /* A driver without an OS file handle can pause on both input and output.
     * The callback runs only after the buffered output has drained. */
    MockChannel source = {0}, sink = {0};
    a = Tcl_CreateInterp();
    input = Tcl_CreateChannel(&mock_driver, "mockin", &source, TCL_READABLE);
    writer = Tcl_CreateChannel(&mock_driver, "mockout", &sink, TCL_WRITABLE);
    assert(a && input && writer);
    Tcl_RegisterChannel(a, input);
    Tcl_RegisterChannel(a, writer);
    assert(Tcl_Eval(a, "fconfigure mockin -translation binary; "
                       "fconfigure mockout -translation binary; "
                       "fcopy mockin mockout -command {set done}") == TCL_OK);
    assert(source.nonblocking && sink.nonblocking);
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS));
    assert(!Tcl_GetVar(a, "done", TCL_GLOBAL_ONLY));
    assert(source.watch == TCL_READABLE);
    assert(!Tcl_DoOneEvent(TCL_TIMER_EVENTS | TCL_DONT_WAIT));
    source.ready = 1;
    Tcl_NotifyChannel(input, TCL_READABLE);
    assert(!Tcl_GetVar(a, "done", TCL_GLOBAL_ONLY));
    assert(sink.watch == TCL_WRITABLE);
    assert(!Tcl_DoOneEvent(TCL_TIMER_EVENTS | TCL_DONT_WAIT));
    sink.ready = 1;
    Tcl_NotifyChannel(writer, TCL_WRITABLE);
    while (!Tcl_GetVar(a, "done", TCL_GLOBAL_ONLY))
        assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS));
    assert(!strcmp(Tcl_GetVar(a, "done", TCL_GLOBAL_ONLY), "3"));
    assert(sink.position == 3 && !memcmp(sink.bytes, "abc", 3));
    assert(!source.nonblocking && !sink.nonblocking);
    Tcl_DeleteInterp(a);
    assert(source.closed == 1 && sink.closed == 1);

    /* Interpreter deletion cancels an armed readiness subscription. */
    source = (MockChannel){0};
    sink = (MockChannel){0};
    a = Tcl_CreateInterp();
    b = Tcl_CreateInterp();
    input = Tcl_CreateChannel(&mock_driver, "mockin", &source, TCL_READABLE);
    writer = Tcl_CreateChannel(&mock_driver, "mockout", &sink, TCL_WRITABLE);
    Tcl_RegisterChannel(a, input); Tcl_RegisterChannel(b, input);
    Tcl_RegisterChannel(a, writer); Tcl_RegisterChannel(b, writer);
    assert(Tcl_Eval(a, "fcopy mockin mockout -command {set unexpected}") == TCL_OK);
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS));
    assert(source.watch == TCL_READABLE);
    Tcl_DeleteInterp(a);
    assert(!source.watch && !source.nonblocking && !sink.nonblocking);
    Tcl_NotifyChannel(input, TCL_READABLE);
    assert(!Tcl_DoOneEvent(TCL_TIMER_EVENTS | TCL_DONT_WAIT));
    Tcl_DeleteInterp(b);
    assert(source.closed == 1 && sink.closed == 1);

    /* Closing the input cancels the callback but preserves queued output. */
    source = (MockChannel){.ready = 1};
    sink = (MockChannel){0};
    a = Tcl_CreateInterp();
    input = Tcl_CreateChannel(&mock_driver, "mockin", &source, TCL_READABLE);
    writer = Tcl_CreateChannel(&mock_driver, "mockout", &sink, TCL_WRITABLE);
    Tcl_RegisterChannel(a, input);
    Tcl_RegisterChannel(a, writer);
    assert(Tcl_Eval(a, "fconfigure mockin -translation binary; "
                       "fconfigure mockout -translation binary; "
                       "fcopy mockin mockout -command {set cancelled}") == TCL_OK);
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS));
    assert(Tcl_OutputBuffered(writer) == 3);
    assert(Tcl_UnregisterChannel(a, input) == TCL_OK);
    sink.ready = 1;
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS));
    assert(sink.position == 3 && !memcmp(sink.bytes, "abc", 3));
    assert(!Tcl_GetVar(a, "cancelled", TCL_GLOBAL_ONLY));
    Tcl_DeleteInterp(a);
    assert(source.closed == 1 && sink.closed == 1);

    /* A custom writer's pending nonblocking output survives close as well. */
    sink = (MockChannel){0};
    a = Tcl_CreateInterp();
    writer = Tcl_CreateChannel(&mock_driver, "mockout", &sink, TCL_WRITABLE);
    Tcl_RegisterChannel(a, writer);
    assert(Tcl_SetChannelOption(a, writer, "-blocking", "0") == TCL_OK);
    assert(Tcl_SetChannelOption(a, writer, "-buffering", "none") == TCL_OK);
    assert(Tcl_Write(writer, "abc", 3) == 3);
    assert(Tcl_UnregisterChannel(a, writer) == TCL_OK && !sink.closed);
    sink.ready = 1;
    assert(Tcl_DoOneEvent(TCL_TIMER_EVENTS));
    assert(sink.closed == 1 && sink.position == 3 && !memcmp(sink.bytes, "abc", 3));
    Tcl_DeleteInterp(a);

    /* Driver watches aggregate masks; self-removal and close in a callback
     * must not leave the dispatcher holding a freed channel or handler. */
    source = (MockChannel){0};
    input = Tcl_CreateChannel(&mock_driver, "watched", &source, TCL_READABLE);
    HandlerTest h1 = {input, 0, 0}, h2 = {input, 0, 1};
    Tcl_CreateChannelHandler(input, TCL_READABLE, handler_test, &h1);
    Tcl_CreateChannelHandler(input, TCL_READABLE, handler_test, &h2);
    assert(source.watch == TCL_READABLE);
    Tcl_NotifyChannel(input, TCL_READABLE);
    assert(h1.calls == 1 && h2.calls == 1 && source.closed == 1 && !source.watch);

    source = (MockChannel){0};
    input = Tcl_CreateChannel(&mock_driver, "buffered", &source, TCL_READABLE);
    h1 = (HandlerTest){input, 0, 0};
    assert(Tcl_Ungets(input, "z", 1, 0) == 1);
    Tcl_CreateChannelHandler(input, TCL_READABLE, handler_test, &h1);
    assert(!Tcl_DoOneEvent(TCL_TIMER_EVENTS | TCL_DONT_WAIT));
    assert(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT));
    assert(h1.calls == 1 && !source.watch);
    assert(Tcl_Close(NULL, input) == TCL_OK);

    /* Real pipe readability is delivered through the Unix notifier. */
    a = Tcl_CreateInterp();
    assert(Tcl_Eval(a,
        "lassign [chan pipe] r w; fconfigure $r -blocking 0; "
        "fileevent $r readable {set result [read $r]; fileevent $r readable {}}; "
        "set before [chan event $r readable]; puts -nonewline $w abc; flush $w; "
        "vwait result") == TCL_OK);
    assert(!strcmp(Tcl_GetVar(a, "result", TCL_GLOBAL_ONLY), "abc"));
    assert(strstr(Tcl_GetVar(a, "before", TCL_GLOBAL_ONLY), "set result"));
    assert(Tcl_Eval(a, "chan event $r readable") == TCL_OK);
    assert(!strcmp(Tcl_GetStringResult(a), ""));
    Tcl_DeleteInterp(a);

    /* A shared channel keeps the other interpreter's script after detach. */
    a = Tcl_CreateInterp(); b = Tcl_CreateInterp();
    assert(Tcl_CreatePipe(a, &input, &writer, 0) == TCL_OK);
    Tcl_RegisterChannel(b, input);
    snprintf(command, sizeof(command), "fileevent %s readable {set hit yes}",
             Tcl_GetChannelName(input));
    assert(Tcl_Eval(a, command) == TCL_OK && Tcl_Eval(b, command) == TCL_OK);
    assert(Tcl_UnregisterChannel(a, input) == TCL_OK);
    assert(Tcl_Write(writer, "x", 1) == 1 && Tcl_Flush(writer) == TCL_OK);
    assert(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT));
    assert(!Tcl_GetVar(a, "hit", TCL_GLOBAL_ONLY));
    assert(!strcmp(Tcl_GetVar(b, "hit", TCL_GLOBAL_ONLY), "yes"));
    Tcl_DeleteInterp(a);
    Tcl_DeleteInterp(b);

    a = Tcl_CreateInterp();
    assert(Tcl_Eval(a,
        "lassign [chan pipe] r w; "
        "fileevent $r readable {close $r; set finished 1}; "
        "puts -nonewline $w x; flush $w; vwait finished") == TCL_OK);
    Tcl_DeleteInterp(a);

    a = Tcl_CreateInterp();
    assert(Tcl_Eval(a,
        "lassign [chan pipe] r w; "
        "fileevent $r readable {error event_failure}; "
        "puts -nonewline $w x; flush $w") == TCL_OK);
    assert(Tcl_DoOneEvent(TCL_FILE_EVENTS | TCL_DONT_WAIT));
    assert(Tcl_Eval(a, "fileevent $r readable") == TCL_OK);
    assert(!strcmp(Tcl_GetStringResult(a), ""));
    Tcl_DeleteInterp(a);
    unlink(path);
    return 0;
}
