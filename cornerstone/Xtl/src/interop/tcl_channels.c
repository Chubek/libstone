/* Independent, POSIX-backed channel subset. See xtl_tcl_channels.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "channels_internal.h"
#include "event_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>

extern char **environ;

enum { TR_LF, TR_AUTO, TR_CR, TR_CRLF, TR_BINARY };
enum { BUFFER_FULL, BUFFER_LINE, BUFFER_NONE };
static const char *const translations[] = {"lf", "auto", "cr", "crlf", "binary", NULL};
static const char *const buffering_modes[] = {"full", "line", "none", NULL};
static const char *const profile_names[] = {"strict", "tcl8", "replace", NULL};
static const int profile_flags[] = {
    TCL_ENCODING_PROFILE_STRICT, TCL_ENCODING_PROFILE_TCL8, TCL_ENCODING_PROFILE_REPLACE
};

typedef struct {
    char *bytes;
    size_t start, end, capacity;
} ChannelBuffer;
typedef struct ChannelCopy ChannelCopy;
typedef struct ChannelHandler {
    struct ChannelHandler *next;
    Tcl_ChannelProc *proc;
    void *data;
    unsigned long id;
    int mask;
} ChannelHandler;
typedef struct ScriptEvent ScriptEvent;
typedef struct BufferedEvent BufferedEvent;
typedef struct InterpChannels InterpChannels;
typedef struct Registration {
    Tcl_Interp *interp;
    Tcl_Channel channel;
    InterpChannels *owner;
    struct Registration *next;
    struct Registration *ownerNext;
} Registration;
struct InterpChannels {
    Registration *head;
};
struct Tcl_Channel_ {
    const Tcl_ChannelType *type;
    void *data;
    char *name;
    int mode, eof, physical_eof, blocked, refs, closing;
    int nonblocking, saved_nonblocking, buffering, buffer_size, profile;
    int in_translation, out_translation, skip_lf;
    int in_eofchar;
    Tcl_Encoding encoding;
    ChannelBuffer input, output;
    Tcl_TimerToken flush_timer;
    int flush_error, write_half_pending;
    ChannelCopy *read_copy, *write_copy;
    FILE *stream[2];
    Registration *registrations;
    ChannelHandler *handlers;
    ScriptEvent *scripts;
    unsigned long next_handler;
    int active_notify, watch_mask, destroyed;
    BufferedEvent *readable_event;
};
static _Thread_local Tcl_Channel stdch[3];
static _Thread_local int stdinit[3];
static _Thread_local Registration *unowned;
static const char channel_assoc_key[] = "xtl::c-api-channels";
static int flush_output(Tcl_Channel c);
static void cancel_copies(Tcl_Channel c, Tcl_Interp *interp, int directions);
static int synchronous_copy(Tcl_Channel c);
static int set_blocking(Tcl_Channel c, int nonblocking);
static void drain_output(void *data);
static int finish_close(Tcl_Interp *ip, Tcl_Channel c, int error);
static void clear_channel_events(Tcl_Channel c);
static void clear_interp_events(Tcl_Channel c, Tcl_Interp *ip);
static void update_channel_watch(Tcl_Channel c);
static int flush_channel(Tcl_Channel c);
static void cancel_drain(Tcl_Channel c);
static Tcl_Channel new_channel(const Tcl_ChannelType *, const char *, void *, int);
static void pipeline_posix_error(Tcl_Interp *, const char *, const char *);
static void delete_interp_channels(void *data, Tcl_Interp *interp) {
    InterpChannels *owner = data;
    /* Unlink each registration before invoking a driver close callback: a
     * callback may unregister another channel or register new assoc data. */
    while (owner->head) {
        Tcl_Channel ch = owner->head->channel;
        Tcl_UnregisterChannel(interp, ch);
    }
    free(owner);
}
static int stdindex(int type) {
    return type == TCL_STDIN ? 0 : type == TCL_STDOUT ? 1 : type == TCL_STDERR ? 2 : -1;
}
static void error_result(Tcl_Interp *ip, const char *prefix) {
    if (ip) {
        char text[512];
        snprintf(text, sizeof(text), "%s: %s", prefix, strerror(errno));
        Tcl_SetObjResult(ip, Tcl_NewStringObj(text, -1));
    }
}
static int file_close(void *data, Tcl_Interp *ip, int flags) {
    (void)ip;
    if (flags) return EINVAL;
    return close((int)(intptr_t)data) == 0 ? 0 : errno;
}
static int file_read(void *data, char *buf, int n, int *err) {
    ssize_t r = read((int)(intptr_t)data, buf, (size_t)n);
    if (r < 0) *err = errno;
    return (int)r;
}
static int file_write(void *data, const char *buf, int n, int *err) {
    /* A closed pipe must produce an I/O error without changing the
     * embedding application's signal dispositions. */
    sigset_t signal, previous, pending;
    sigemptyset(&signal);
    sigaddset(&signal, SIGPIPE);
    *err = pthread_sigmask(SIG_BLOCK, &signal, &previous);
    if (*err) return -1;
    int was_pending = sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE);
    ssize_t r = write((int)(intptr_t)data, buf, (size_t)n);
    if (r < 0) {
        *err = errno;
        if (*err == EPIPE && !was_pending && sigpending(&pending) == 0 &&
            sigismember(&pending, SIGPIPE)) {
            int received;
            sigwait(&signal, &received);
        }
    }
    pthread_sigmask(SIG_SETMASK, &previous, NULL);
    return (int)r;
}
static int file_handle(void *data, int direction, void **out) {
    (void)direction; *out = data; return TCL_OK;
}
static long long file_seek(void *data, long long off, int whence, int *err) {
    if ((long long)(off_t)off != off) { *err = EOVERFLOW; return -1; }
    off_t pos = lseek((int)(intptr_t)data, (off_t)off, whence);
    if (pos == (off_t)-1) *err = errno;
    return (long long)pos;
}
static int file_truncate(void *data, long long length) {
    if ((long long)(off_t)length != length) return EOVERFLOW;
    return ftruncate((int)(intptr_t)data, (off_t)length) ? errno : 0;
}
static int file_block_mode(void *data, int mode) {
    int fd = (int)(intptr_t)data;
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0) return errno;
    int updated = mode == TCL_MODE_NONBLOCKING ? flags | O_NONBLOCK : flags & ~O_NONBLOCK;
    return updated == flags || fcntl(fd, F_SETFL, updated) == 0 ? 0 : errno;
}
static void file_ready(void *data, int mask) { Tcl_NotifyChannel(data, mask); }
static const Tcl_ChannelType filetype = {
    .typeName = "file", .version = TCL_CHANNEL_VERSION_5,
    .inputProc = file_read, .outputProc = file_write,
    .getHandleProc = file_handle, .close2Proc = file_close,
    .blockModeProc = file_block_mode, .wideSeekProc = file_seek, .truncateProc = file_truncate
};

static int socket_close(void *data, Tcl_Interp *ip, int flags) {
    (void)ip;
    int fd = (int)(intptr_t)data;
    if (!flags) return close(fd) == 0 ? 0 : errno;
    if (flags != TCL_CLOSE_READ && flags != TCL_CLOSE_WRITE) return EINVAL;
    return shutdown(fd, flags == TCL_CLOSE_READ ? SHUT_RD : SHUT_WR) == 0 ? 0 : errno;
}
static const Tcl_ChannelType sockettype = {
    .typeName = "tcp", .version = TCL_CHANNEL_VERSION_5,
    .inputProc = file_read, .outputProc = file_write,
    .getHandleProc = file_handle, .close2Proc = socket_close,
    .blockModeProc = file_block_mode
};
static int fd_driver(const Tcl_ChannelType *type) {
    return type == &filetype || type == &sockettype;
}

typedef struct {
    Tcl_Channel channel;
    int reader, writer, errors;
    int nonblocking;
    ChannelBuffer detached_output;
    Tcl_Size count;
    pid_t pids[];
} CommandPipe;

static int close_fd(int *fd)
{
    int old = *fd;
    *fd = -1;
    return old < 0 || close(old) == 0 ? 0 : errno;
}

static pid_t wait_child(pid_t pid, int *status)
{
    pid_t rc;
    do { rc = waitpid(pid, status, 0); } while (rc < 0 && errno == EINTR);
    return rc;
}

static int command_read(void *data, char *bytes, int size, int *error)
{
    CommandPipe *pipe = data;
    return file_read((void *)(intptr_t)pipe->reader, bytes, size, error);
}

static int command_write(void *data, const char *bytes, int size, int *error)
{
    CommandPipe *pipe = data;
    return file_write((void *)(intptr_t)pipe->writer, bytes, size, error);
}

static int command_handle(void *data, int direction, void **out)
{
    CommandPipe *pipe = data;
    int fd = direction == TCL_READABLE ? pipe->reader : pipe->writer;
    if (fd < 0) { errno = EBADF; return TCL_ERROR; }
    *out = (void *)(intptr_t)fd;
    return TCL_OK;
}

static int command_block_mode(void *data, int mode)
{
    CommandPipe *pipe = data;
    int error = 0;
    if (pipe->reader >= 0) error = file_block_mode((void *)(intptr_t)pipe->reader, mode);
    if (error) return error;
    if (pipe->writer >= 0) error = file_block_mode((void *)(intptr_t)pipe->writer, mode);
    if (error && pipe->reader >= 0)
        (void)file_block_mode((void *)(intptr_t)pipe->reader, pipe->nonblocking);
    if (!error) pipe->nonblocking = mode == TCL_MODE_NONBLOCKING;
    return error;
}

static void command_watch(void *data, int mask)
{
    CommandPipe *pipe = data;
    int endpoints[] = {pipe->reader, pipe->writer};
    int directions[] = {TCL_READABLE, TCL_WRITABLE};
    for (int i = 0; i < 2; i++) {
        int fd = endpoints[i], events = mask & (directions[i] | TCL_EXCEPTION);
        if (fd < 0) continue;
        if (events) Xtl_SetFileWatch(fd, pipe->channel, events, file_ready, pipe->channel);
        else Xtl_ClearFileWatch(fd, pipe->channel);
    }
}

static void *reap_command(void *data)
{
    CommandPipe *pipe = data;
    ChannelBuffer *out = &pipe->detached_output;
    close_fd(&pipe->errors);
    if (out->end == out->start ||
        (pipe->writer >= 0 && file_block_mode((void *)(intptr_t)pipe->writer, TCL_MODE_NONBLOCKING)))
        close_fd(&pipe->writer);

    /* A later stage can exit while the first stage is still waiting for
     * input. Reap any finished child while writing detached output. */
    Tcl_Size remaining = pipe->count;
    while (remaining || pipe->writer >= 0) {
        for (Tcl_Size i = 0; i < pipe->count; i++) {
            if (!pipe->pids[i]) continue;
            int status;
            pid_t rc = remaining == 1 && pipe->writer < 0
                       ? wait_child(pipe->pids[i], &status) : waitpid(pipe->pids[i], &status, WNOHANG);
            if (!rc || (rc < 0 && errno == EINTR)) continue;
            pipe->pids[i] = 0;
            remaining--;
        }
        while (out->end > out->start) {
            if (pipe->writer < 0) break;
            size_t pending = out->end - out->start;
            int error, n = command_write(pipe, out->bytes + out->start,
                                        pending > INT_MAX ? INT_MAX : (int)pending, &error);
            if (n > 0) out->start += (size_t)n;
            else if (n == 0 || error != EINTR) {
                if (n == 0 || (error != EAGAIN && error != EWOULDBLOCK)) close_fd(&pipe->writer);
                break;
            }
        }
        if (out->end == out->start) close_fd(&pipe->writer);
        if (remaining > 1 || pipe->writer >= 0) {
            struct pollfd writable = {.fd = pipe->writer, .events = POLLOUT};
            (void)poll(&writable, 1, 50);
        }
    }
    free(out->bytes);
    free(pipe);
    return NULL;
}

static void detach_command(CommandPipe *pipe)
{
    pthread_attr_t attrs;
    int error = pthread_attr_init(&attrs);
    if (!error) {
        pthread_t thread;
        error = pthread_attr_setdetachstate(&attrs, PTHREAD_CREATE_DETACHED);
        if (!error) error = pthread_create(&thread, &attrs, reap_command, pipe);
        pthread_attr_destroy(&attrs);
    }
    if (error) reap_command(pipe);
}

static void child_signal(int sig, const char **name, const char **message)
{
    static const struct { int number; const char *name, *message; } known[] = {
        {SIGHUP, "SIGHUP", "hangup"}, {SIGINT, "SIGINT", "interrupt"},
        {SIGQUIT, "SIGQUIT", "quit"}, {SIGILL, "SIGILL", "illegal instruction"},
        {SIGABRT, "SIGABRT", "abort"}, {SIGFPE, "SIGFPE", "floating-point exception"},
        {SIGKILL, "SIGKILL", "kill"}, {SIGSEGV, "SIGSEGV", "segmentation violation"},
        {SIGPIPE, "SIGPIPE", "write on pipe with no readers"},
        {SIGALRM, "SIGALRM", "alarm clock"},
        {SIGTERM, "SIGTERM", "software termination signal"}
    };
    for (size_t i = 0; i < sizeof(known) / sizeof(*known); i++)
        if (sig == known[i].number) {
            *name = known[i].name;
            *message = known[i].message;
            return;
        }
    *name = "unknown signal";
    *message = strsignal(sig);
}

static int report_children(Tcl_Interp *ip, CommandPipe *pipe)
{
    int failed = 0, exited_abnormally = 0;
    for (Tcl_Size i = 0; i < pipe->count; i++) {
        pid_t pid = pipe->pids[i];
        int status;
        if (wait_child(pid, &status) < 0) {
            failed = 1;
            if (ip) {
                const char *message = Tcl_PosixError(ip);
                Tcl_SetObjResult(ip, Tcl_ObjPrintf("error waiting for process: %s", message));
            }
        } else if (WIFEXITED(status) && WEXITSTATUS(status)) {
            failed = exited_abnormally = 1;
            if (ip) {
                Tcl_Obj *values[] = {Tcl_NewStringObj("CHILDSTATUS", -1),
                                     Tcl_NewWideIntObj(pid), Tcl_NewIntObj(WEXITSTATUS(status))};
                Tcl_SetObjErrorCode(ip, Tcl_NewListObj(3, values));
            }
        } else if (WIFSIGNALED(status)) {
            failed = 1;
            if (ip) {
                const char *name, *message;
                child_signal(WTERMSIG(status), &name, &message);
                Tcl_Obj *values[] = {Tcl_NewStringObj("CHILDKILLED", -1), Tcl_NewWideIntObj(pid),
                                     Tcl_NewStringObj(name, -1), Tcl_NewStringObj(message, -1)};
                Tcl_SetObjErrorCode(ip, Tcl_NewListObj(4, values));
                Tcl_SetObjResult(ip, Tcl_ObjPrintf("child killed: %s", message));
            }
        }
    }
    if (ip && exited_abnormally)
        Tcl_SetObjResult(ip, Tcl_NewStringObj("child process exited abnormally", -1));
    if (ip && pipe->errors >= 0) {
        if (lseek(pipe->errors, 0, SEEK_SET) < 0) {
            pipeline_posix_error(ip, "cannot seek stderr output file", NULL);
            return -1;
        }
        Tcl_Channel errors = new_channel(&filetype, NULL, (void *)(intptr_t)pipe->errors, TCL_READABLE);
        if (errors) {
            pipe->errors = -1;
            Tcl_SetChannelOption(NULL, errors, "-profile", "replace");
            Tcl_Obj *message = Tcl_NewObj();
            Tcl_IncrRefCount(message);
            Tcl_Size count = Tcl_ReadChars(errors, message, TCL_INDEX_NONE, 0);
            int error = errno;
            Tcl_Close(NULL, errors);
            if (count > 0) {
                Tcl_SetObjResult(ip, message);
                failed = 1;
            } else if (count < 0) {
                errno = error;
                const char *reason = Tcl_PosixError(ip);
                Tcl_SetObjResult(ip, Tcl_ObjPrintf("error reading stderr output file: %s", reason));
                failed = 1;
            }
            Tcl_DecrRefCount(message);
        } else {
            error_result(ip, "cannot read stderr output file");
            failed = 1;
        }
    }
    return failed ? -1 : 0;
}

static int command_close(void *data, Tcl_Interp *ip, int flags)
{
    CommandPipe *pipe = data;
    int detach = !flags && (pipe->nonblocking || (ip && Tcl_InterpDeleted(ip)));
    int error = 0;
    if (!flags || flags == TCL_CLOSE_READ) {
        if (pipe->reader >= 0) Xtl_ClearFileWatch(pipe->reader, pipe->channel);
        error = close_fd(&pipe->reader);
    }
    if (!flags || flags == TCL_CLOSE_WRITE) {
        if (pipe->writer >= 0) Xtl_ClearFileWatch(pipe->writer, pipe->channel);
        if (!detach || pipe->detached_output.start == pipe->detached_output.end) {
            int write_error = close_fd(&pipe->writer);
            if (!error) error = write_error;
        }
    }
    if (flags) return error;
    if (detach) {
        close_fd(&pipe->errors);
        detach_command(pipe);
    } else {
        int result = report_children(error ? NULL : ip, pipe);
        close_fd(&pipe->errors);
        free(pipe);
        if (!error) return result;
    }
    return error;
}

static const Tcl_ChannelType commandtype = {
    .typeName = "pipe", .version = TCL_CHANNEL_VERSION_5,
    .inputProc = command_read, .outputProc = command_write,
    .watchProc = command_watch, .getHandleProc = command_handle,
    .close2Proc = command_close, .blockModeProc = command_block_mode
};

typedef struct ScriptEvents {
    ScriptEvent *head;
} ScriptEvents;
struct ScriptEvent {
    ScriptEvent *channel_next, *owner_next;
    ScriptEvents *owner;
    Tcl_Channel channel;
    Tcl_Interp *interp;
    Tcl_Obj *script;
    unsigned long id;
    int mask;
};
static const char script_event_key[] = "xtl::channel-script-events";
static _Thread_local unsigned long script_event_id;

static void release_channel(Tcl_Channel c) {
    if (--c->active_notify == 0 && c->destroyed) free(c);
}

struct BufferedEvent { Tcl_Event event; Tcl_Channel channel; };
static int delete_buffered_event(Tcl_Event *event, void *data) {
    return event == data;
}
static int buffered_ready(Tcl_Event *event, int flags) {
    if (!(flags & TCL_FILE_EVENTS)) return 0;
    Tcl_Channel c = ((BufferedEvent *)event)->channel;
    c->readable_event = NULL;
    if (!c->closing && c->input.end > c->input.start && !c->blocked)
        Tcl_NotifyChannel(c, TCL_READABLE);
    return 1;
}

static void update_channel_watch(Tcl_Channel c) {
    if (c->closing) return;
    int mask = 0;
    for (ChannelHandler *h = c->handlers; h; h = h->next) mask |= h->mask;
    mask &= c->mode | TCL_EXCEPTION;
    if ((mask & TCL_READABLE) && c->input.end > c->input.start && !c->blocked) {
        if (!c->readable_event) {
            BufferedEvent *event = Tcl_Alloc(sizeof(*event));
            event->event.proc = buffered_ready;
            event->channel = c;
            c->readable_event = event;
            Tcl_QueueEvent(&event->event, TCL_QUEUE_TAIL);
        }
    } else if (c->readable_event) {
        Tcl_DeleteEvents(delete_buffered_event, c->readable_event);
        c->readable_event = NULL;
    }
    if (mask == c->watch_mask) return;
    c->watch_mask = mask;
    if (fd_driver(c->type)) {
        int fd = (int)(intptr_t)c->data;
        if (mask) Xtl_SetFileWatch(fd, c, mask, file_ready, c);
        else Xtl_ClearFileWatch(fd, c);
    } else if (c->type->watchProc) {
        c->active_notify++;
        c->type->watchProc(c->data, mask);
        release_channel(c);
    }
}

void Tcl_CreateChannelHandler(Tcl_Channel c, int mask, Tcl_ChannelProc *proc, void *data) {
    if (!c || c->closing || !proc) return;
    ChannelHandler *h = c->handlers;
    while (h && (h->proc != proc || h->data != data)) h = h->next;
    if (!h) {
        h = calloc(1, sizeof(*h));
        if (!h) return;
        h->proc = proc; h->data = data; h->id = ++c->next_handler;
        h->next = c->handlers; c->handlers = h;
    }
    h->mask = mask & (TCL_READABLE | TCL_WRITABLE | TCL_EXCEPTION);
    update_channel_watch(c);
}

void Tcl_DeleteChannelHandler(Tcl_Channel c, Tcl_ChannelProc *proc, void *data) {
    if (!c || c->closing) return;
    ChannelHandler **slot = &c->handlers;
    while (*slot && ((*slot)->proc != proc || (*slot)->data != data)) slot = &(*slot)->next;
    if (*slot) {
        ChannelHandler *h = *slot;
        *slot = h->next;
        free(h);
        update_channel_watch(c);
    }
}

void Tcl_NotifyChannel(Tcl_Channel c, int mask) {
    if (!c || c->closing || c->active_notify) return;
    c->active_notify++;
    unsigned long last = c->next_handler, cursor = 0;
    while (!c->closing) {
        ChannelHandler *chosen = NULL;
        for (ChannelHandler *h = c->handlers; h; h = h->next)
            if (h->id > cursor && h->id <= last && (h->mask & mask) &&
                (!chosen || h->id < chosen->id)) chosen = h;
        if (!chosen) break;
        cursor = chosen->id;
        Tcl_ChannelProc *proc = chosen->proc;
        void *data = chosen->data;
        int events = chosen->mask & mask;
        proc(data, events);
    }
    if (!c->closing) update_channel_watch(c);
    release_channel(c);
}

static void script_ready(void *data, int mask);
static void remove_script_event(ScriptEvent *event) {
    ScriptEvent **slot = &event->owner->head;
    while (*slot && *slot != event) slot = &(*slot)->owner_next;
    if (*slot) *slot = event->owner_next;
    slot = &event->channel->scripts;
    while (*slot && *slot != event) slot = &(*slot)->channel_next;
    if (*slot) *slot = event->channel_next;
    Tcl_DeleteChannelHandler(event->channel, script_ready, event);
    Tcl_DecrRefCount(event->script);
    free(event);
}

static void delete_script_events(void *data, Tcl_Interp *ip) {
    (void)ip;
    ScriptEvents *owner = data;
    while (owner->head) remove_script_event(owner->head);
    free(owner);
}

static void clear_interp_events(Tcl_Channel c, Tcl_Interp *ip) {
    ScriptEvent *event = c->scripts;
    while (event) {
        ScriptEvent *next = event->channel_next;
        if (event->interp == ip) remove_script_event(event);
        event = next;
    }
}

static void clear_channel_events(Tcl_Channel c) {
    while (c->scripts) remove_script_event(c->scripts);
    while (c->handlers) {
        ChannelHandler *h = c->handlers;
        c->handlers = h->next;
        free(h);
    }
    if (c->readable_event) {
        Tcl_DeleteEvents(delete_buffered_event, c->readable_event);
        c->readable_event = NULL;
    }
    if (c->watch_mask) {
        c->watch_mask = 0;
        if (fd_driver(c->type)) Xtl_ClearFileWatch((int)(intptr_t)c->data, c);
        else if (c->type->watchProc) c->type->watchProc(c->data, 0);
    }
}

static void script_ready(void *data, int mask) {
    (void)mask;
    ScriptEvent *event = data;
    Tcl_Interp *ip = event->interp;
    unsigned long id = event->id;
    Tcl_Obj *script = event->script;
    Tcl_IncrRefCount(script);
    Tcl_Preserve(ip);
    Tcl_InterpState saved = Tcl_SaveInterpState(ip, TCL_OK);
    int status = Tcl_EvalObjEx(ip, script, TCL_EVAL_GLOBAL);
    if (status != TCL_OK && !Tcl_InterpDeleted(ip)) {
        ScriptEvents *owner = Tcl_GetAssocData(ip, script_event_key, NULL);
        ScriptEvent *current = owner ? owner->head : NULL;
        while (current && current->id != id) current = current->owner_next;
        if (current) remove_script_event(current);
        Tcl_Obj *words[] = {Tcl_NewStringObj("::error", -1), Tcl_GetObjResult(ip)};
        Tcl_IncrRefCount(words[0]); Tcl_IncrRefCount(words[1]);
        Tcl_Obj *report = Tcl_NewListObj(2, words);
        Tcl_IncrRefCount(report);
        Tcl_Obj *later[] = {Tcl_NewStringObj("::after", -1), Tcl_NewStringObj("idle", -1), report};
        Tcl_IncrRefCount(later[0]); Tcl_IncrRefCount(later[1]);
        Tcl_EvalObjv(ip, 3, later, TCL_EVAL_GLOBAL | TCL_EVAL_NOERR);
        Tcl_DecrRefCount(later[1]); Tcl_DecrRefCount(later[0]);
        Tcl_DecrRefCount(report); Tcl_DecrRefCount(words[1]); Tcl_DecrRefCount(words[0]);
    }
    if (saved) Tcl_RestoreInterpState(ip, saved);
    Tcl_DecrRefCount(script);
    Tcl_Release(ip);
}

int Xtl_ChannelEvent(Tcl_Interp *ip, Tcl_Channel c, int mask, Tcl_Obj *script) {
    ScriptEvents *owner = Tcl_GetAssocData(ip, script_event_key, NULL);
    ScriptEvent *event = owner ? owner->head : NULL;
    while (event && (event->channel != c || event->mask != mask)) event = event->owner_next;
    if (!script) {
        Tcl_SetObjResult(ip, event ? event->script : Tcl_NewObj());
        return TCL_OK;
    }
    Tcl_Size length;
    Tcl_GetStringFromObj(script, &length);
    if (!length) {
        if (event) remove_script_event(event);
        Tcl_ResetResult(ip);
        return TCL_OK;
    }
    if (!owner) {
        owner = calloc(1, sizeof(*owner));
        if (!owner) return TCL_ERROR;
        Tcl_SetAssocData(ip, script_event_key, delete_script_events, owner);
    }
    if (!event) {
        event = calloc(1, sizeof(*event));
        if (!event) return TCL_ERROR;
        event->channel = c; event->interp = ip; event->owner = owner;
        event->id = ++script_event_id; event->mask = mask;
        event->owner_next = owner->head; owner->head = event;
        event->channel_next = c->scripts; c->scripts = event;
    } else {
        Tcl_DecrRefCount(event->script);
    }
    event->script = script;
    Tcl_IncrRefCount(script);
    Tcl_CreateChannelHandler(c, mask, script_ready, event);
    Tcl_ResetResult(ip);
    return TCL_OK;
}
static Tcl_Channel new_channel(const Tcl_ChannelType *type, const char *name, void *data, int mask) {
    if (!type) { errno = EINVAL; return NULL; }
    Tcl_Channel ch = calloc(1, sizeof(*ch));
    if (!ch) return NULL;
    ch->type = type; ch->data = data; ch->mode = mask & (TCL_READABLE|TCL_WRITABLE);
    if (name && !(ch->name = strdup(name))) { free(ch); return NULL; }
    ch->encoding = Tcl_GetEncoding(NULL, NULL);
    ch->buffer_size = 4096;
    ch->in_translation = TR_AUTO;
    if (fd_driver(type)) {
        int fd = (int)(intptr_t)data;
        int flags = fcntl(fd, F_GETFL);
        ch->nonblocking = flags >= 0 && (flags & O_NONBLOCK);
        if (isatty(fd)) ch->buffering = BUFFER_LINE;
    }
    return ch;
}
Tcl_Channel Tcl_CreateChannel(const Tcl_ChannelType *type, const char *name, void *data, int mask) {
    Tcl_Channel ch = new_channel(type, name, data, mask);
    if (!ch) return NULL;
    for (int i = 0; i < 3; i++) {
        if (stdinit[i] && !stdch[i]) { stdch[i] = ch; break; }
    }
    return ch;
}
Tcl_Channel Tcl_MakeFileChannel(void *handle, int mode) {
    char name[48];
    snprintf(name, sizeof(name), "file%d", (int)(intptr_t)handle);
    return Tcl_CreateChannel(&filetype, name, handle, mode);
}

/* Blocking TCP client, including IPv6 and optional local bind. A connecting
 * asynchronous socket needs its own SO_ERROR state machine and is not exposed. */
Tcl_Channel Tcl_OpenTcpClient(Tcl_Interp *ip, int port, const char *host,
                             const char *myaddr, int myport, int async) {
    if (async || !host || port < 0 || port > 65535 || myport < 0 || myport > 65535) {
        errno = async ? ENOTSUP : EINVAL; error_result(ip, "socket"); return NULL;
    }
    char service[8], local[8];
    snprintf(service, sizeof service, "%d", port);
    snprintf(local, sizeof local, "%d", myport);
    struct addrinfo hints = {0}, *remote = NULL;
    hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    int lookup = getaddrinfo(host, service, &hints, &remote);
    if (lookup) {
        if (ip) Tcl_SetObjResult(ip, Tcl_NewStringObj(gai_strerror(lookup), -1));
        return NULL;
    }
    int fd = -1, saved = ECONNREFUSED;
    for (struct addrinfo *a = remote; a; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) { saved = errno; continue; }
        if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) goto next;
        if (myaddr || myport) {
            struct addrinfo lh = {0}, *addresses = NULL;
            lh.ai_family = a->ai_family; lh.ai_socktype = SOCK_STREAM; lh.ai_flags = AI_PASSIVE;
            if (getaddrinfo(myaddr, local, &lh, &addresses)) { errno = EADDRNOTAVAIL; goto next; }
            int bound = 0;
            for (struct addrinfo *b = addresses; b; b = b->ai_next) {
                if (bind(fd, b->ai_addr, b->ai_addrlen) == 0) { bound = 1; break; }
            }
            saved = errno; freeaddrinfo(addresses);
            if (!bound) { errno = saved; goto next; }
        }
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) break;
next:
        saved = errno; close(fd); fd = -1;
    }
    freeaddrinfo(remote);
    if (fd < 0) { errno = saved; error_result(ip, "couldn't open socket"); return NULL; }
    char name[48]; snprintf(name, sizeof name, "sock%d", fd);
    Tcl_Channel ch = Tcl_CreateChannel(&sockettype, name, (void *)(intptr_t)fd, TCL_READABLE | TCL_WRITABLE);
    if (!ch) { close(fd); errno = ENOMEM; error_result(ip, "socket"); return NULL; }
    if (Tcl_SetChannelOption(ip, ch, "-translation", "auto crlf") != TCL_OK) {
        Tcl_Close(NULL, ch); return NULL;
    }
    return ch;
}
int Tcl_CreatePipe(Tcl_Interp *ip, Tcl_Channel *input, Tcl_Channel *output, int flags) {
    (void)flags;
    if (!input || !output || input == output) {
        errno = EINVAL; error_result(ip, "cannot create pipe"); return TCL_ERROR;
    }
    int fds[2];
    if (pipe(fds) < 0) { error_result(ip, "cannot create pipe"); return TCL_ERROR; }
    Tcl_Channel channels[] = {NULL, NULL};
    int modes[] = {TCL_READABLE, TCL_WRITABLE};
    for (int i = 0; i < 2; i++) {
        if (fcntl(fds[i], F_SETFD, FD_CLOEXEC) < 0) break;
        channels[i] = Tcl_MakeFileChannel((void *)(intptr_t)fds[i], modes[i]);
        if (!channels[i]) break;
        Tcl_RegisterChannel(ip, channels[i]);
        if (Tcl_IsChannelRegistered(ip, channels[i])) {
            if (!i) continue;
            *input = channels[0];
            *output = channels[1];
            return TCL_OK;
        }
        errno = ENOMEM;
        break;
    }
    int err = errno;
    for (int i = 0; i < 2; i++) {
        if (!channels[i]) close(fds[i]);
        else if (Tcl_IsChannelRegistered(ip, channels[i])) Tcl_UnregisterChannel(ip, channels[i]);
        else Tcl_Close(NULL, channels[i]);
    }
    errno = err;
    error_result(ip, "cannot create pipe");
    return TCL_ERROR;
}
static void init_std(void) {
    for (int i = 0; i < 3; i++) if (!stdinit[i]) {
        stdinit[i] = 1;
        if (fcntl(i, F_GETFD) != -1) {
            static const char *names[] = {"stdin", "stdout", "stderr"};
            /* Do not let creation auto-fill an earlier missing slot. */
            Tcl_Channel ch = new_channel(&filetype, names[i], (void *)(intptr_t)i,
                                         i ? TCL_WRITABLE : TCL_READABLE);
            if (!ch) continue;
            ch->buffering = i == 2 ? BUFFER_NONE : BUFFER_LINE;
            stdch[i] = ch;
        }
    }
}
Tcl_Channel Tcl_GetStdChannel(int type) {
    int i = stdindex(type); if (i < 0) return NULL;
    init_std(); return stdch[i];
}
void Tcl_SetStdChannel(Tcl_Channel ch, int type) {
    int i = stdindex(type); if (i >= 0) { stdinit[i] = 1; stdch[i] = ch; }
}
static int parse_open_mode(Tcl_Interp *ip, const char *mode, int *open_flags,
                           int *channel_mode, int *binary_mode, int *seek_end) {
    int flags = 0, access = 0, binary = 0, at_end = 0;
    if (!mode) { errno = EINVAL; error_result(ip, "open"); return TCL_ERROR; }
    if (*mode == 'r' || *mode == 'w' || *mode == 'a') {
        int plus = 0;
        for (const char *p = mode + 1; *p; p++) {
            if (*p == 'b' && !binary) binary = 1;
            else if (*p == '+' && !plus) plus = 1;
            else goto bad_mode;
        }
        access = plus ? TCL_READABLE|TCL_WRITABLE : *mode == 'r' ? TCL_READABLE : TCL_WRITABLE;
        flags = plus ? O_RDWR : *mode == 'r' ? O_RDONLY : O_WRONLY;
        if (*mode == 'w') flags |= O_CREAT | O_TRUNC;
        if (*mode == 'a') {
            at_end = 1;
            flags |= O_CREAT;
            if (!plus) flags |= O_APPEND;
        }
    } else {
        static const struct { const char *name; int flags, access; } modes[] = {
            {"RDONLY", O_RDONLY, TCL_READABLE}, {"WRONLY", O_WRONLY, TCL_WRITABLE},
            {"RDWR", O_RDWR, TCL_READABLE|TCL_WRITABLE}, {"APPEND", O_APPEND, 0},
            {"CREAT", O_CREAT, 0}, {"EXCL", O_EXCL, 0}, {"NOCTTY", O_NOCTTY, 0},
            {"NONBLOCK", O_NONBLOCK, 0}, {"TRUNC", O_TRUNC, 0}
        };
        const char **words;
        Tcl_Size count;
        if (Tcl_SplitList(ip, mode, &count, &words) != TCL_OK) return TCL_ERROR;
        for (Tcl_Size i = 0; i < count; i++) {
            if (!strcmp(words[i], "BINARY")) { binary = 1; continue; }
            size_t j = 0;
            while (j < sizeof(modes)/sizeof(modes[0]) && strcmp(words[i], modes[j].name)) j++;
            if (j == sizeof(modes)/sizeof(modes[0]) || (access && modes[j].access)) {
                Tcl_Free((void *)words);
                goto bad_mode;
            }
            flags |= modes[j].flags;
            access |= modes[j].access;
        }
        Tcl_Free((void *)words);
        if (!access) goto bad_mode;
        at_end = !!(flags & O_APPEND);
    }
    *open_flags = flags;
    *channel_mode = access;
    *binary_mode = binary;
    *seek_end = at_end;
    return TCL_OK;
bad_mode:
    if (ip) {
        Tcl_SetObjResult(ip, Tcl_ObjPrintf("illegal access mode \"%s\"", mode));
        Tcl_SetErrorCode(ip, "TCL", "OPENMODE", "INVALID", NULL);
    }
    errno = EINVAL;
    return TCL_ERROR;
}

Tcl_Channel Tcl_OpenFileChannel(Tcl_Interp *ip, const char *path, const char *mode, int permissions) {
    int flags, access, binary, at_end;
    if (!path) { errno = EINVAL; error_result(ip, "open"); return NULL; }
    if (parse_open_mode(ip, mode, &flags, &access, &binary, &at_end) != TCL_OK) return NULL;
    int fd;
    do { fd = open(path, flags | O_CLOEXEC, permissions); } while (fd < 0 && errno == EINTR);
    if (fd < 0) { error_result(ip, path); return NULL; }
    Tcl_Channel ch = Tcl_MakeFileChannel((void *)(intptr_t)fd, access);
    if (!ch) { int e = errno; close(fd); errno = e; error_result(ip, path); }
    else {
        if (at_end) (void)lseek(fd, 0, SEEK_END);
        if (binary) Tcl_SetChannelOption(NULL, ch, "-translation", "binary");
    }
    return ch;
}

typedef struct {
    char **argv;
    int merge_error;
} PipelineStage;

enum { PIPE_INPUT, PIPE_OUTPUT, PIPE_ERROR, PIPE_STREAMS };

static void pipeline_syntax(Tcl_Interp *ip, const char *code, Tcl_Obj *message)
{
    Tcl_SetObjResult(ip, message);
    Tcl_SetErrorCode(ip, "TCL", "OPERATION", "EXEC", code, NULL);
    errno = EINVAL;
}

static void pipeline_posix_error(Tcl_Interp *ip, const char *action, const char *name)
{
    int error = errno;
    const char *reason = Tcl_PosixError(ip);
    Tcl_SetObjResult(ip, name ? Tcl_ObjPrintf("%s \"%s\": %s", action, name, reason)
                              : Tcl_ObjPrintf("%s: %s", action, reason));
    errno = error;
}

/* Keep spawn action sources above stderr so dup2 operations cannot overwrite
 * another stream's source, even if the host originally closed fd 0, 1 or 2. */
static int above_stdio(int fd)
{
    if (fd < 0 || fd > STDERR_FILENO) return fd;
    int result = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    int error = errno;
    close(fd);
    errno = error;
    return result;
}

static int command_pipe_pair(int fds[2])
{
#ifdef __linux__
    if (pipe2(fds, O_CLOEXEC) < 0) return 0;
#else
    if (pipe(fds) < 0) return 0;
    if (fcntl(fds[0], F_SETFD, FD_CLOEXEC) < 0 || fcntl(fds[1], F_SETFD, FD_CLOEXEC) < 0) {
        int error = errno;
        close_fd(&fds[0]);
        close_fd(&fds[1]);
        errno = error;
        return 0;
    }
#endif
    for (int i = 0; i < 2; i++) {
        fds[i] = above_stdio(fds[i]);
        if (fds[i] < 0) {
            int error = errno;
            close_fd(&fds[1 - i]);
            errno = error;
            return 0;
        }
    }
    return 1;
}

static int temporary_command_file(void)
{
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = "/tmp";
    static const char suffix[] = "/xtl-pipe-XXXXXX";
    size_t length = strlen(dir);
    if (length > SIZE_MAX - sizeof(suffix)) { errno = ENAMETOOLONG; return -1; }
    char *path = malloc(length + sizeof(suffix));
    if (!path) return -1;
    memcpy(path, dir, length);
    memcpy(path + length, suffix, sizeof(suffix));
#ifdef __linux__
    int fd = mkostemp(path, O_CLOEXEC);
#else
    int fd = mkstemp(path);
#endif
    if (fd >= 0) {
        if (unlink(path) < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
            int error = errno;
            close_fd(&fd);
            errno = error;
        }
    }
    free(path);
    return above_stdio(fd);
}

static int pipeline_literal(Tcl_Interp *ip, const char *literal, Tcl_Size length)
{
    int fd = temporary_command_file();
    if (fd < 0) {
        pipeline_posix_error(ip, "could not create command input file", NULL);
        return fd;
    }
    Tcl_DString external;
    Tcl_UtfToExternalDString(NULL, literal, length, &external);
    const char *bytes = Tcl_DStringValue(&external);
    Tcl_Size remaining = Tcl_DStringLength(&external);
    while (remaining > 0) {
        ssize_t count = write(fd, bytes, (size_t)remaining);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { if (!count) errno = EIO; break; }
        bytes += count;
        remaining -= count;
    }
    int error = errno;
    Tcl_DStringFree(&external);
    if (!remaining && lseek(fd, 0, SEEK_SET) >= 0) return fd;
    if (!remaining) error = errno;
    close_fd(&fd);
    errno = error;
    pipeline_posix_error(ip, "could not write command input", NULL);
    return fd;
}

static int dup_redirect(Tcl_Interp *ip, Tcl_Channel channel, const char *name, int write)
{
    int direction = write ? TCL_WRITABLE : TCL_READABLE;
    void *handle;
    if (!(Tcl_GetChannelMode(channel) & direction)) {
        Tcl_SetObjResult(ip, Tcl_ObjPrintf("channel \"%s\" wasn't opened for %s", name,
                                         write ? "writing" : "reading"));
        Tcl_SetErrorCode(ip, "TCL", "OPERATION", "EXEC", "BADCHAN", NULL);
        errno = EBADF;
        return -1;
    }
    if (Tcl_GetChannelHandle(channel, direction, &handle) != TCL_OK ||
        (write && Tcl_Flush(channel) != TCL_OK) ||
        (!write && Tcl_InputBuffered(channel) && Tcl_Seek(channel, 0, SEEK_CUR) < 0)) {
        pipeline_posix_error(ip, "could not redirect channel", name);
        return -1;
    }
    if (write && Tcl_OutputBuffered(channel)) {
        errno = EAGAIN;
        pipeline_posix_error(ip, "could not redirect channel", name);
        return -1;
    }
    int fd = fcntl((int)(intptr_t)handle, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    if (fd < 0) pipeline_posix_error(ip, "could not redirect channel", name);
    return fd;
}

static int redirect_file(Tcl_Interp *ip, const char *name, int flags, int channel)
{
    if (channel) {
        Tcl_Channel target = Tcl_GetChannel(ip, name, NULL);
        if (target) return dup_redirect(ip, target, name, flags != O_RDONLY);
        Tcl_SetObjResult(ip, Tcl_ObjPrintf("can not find channel named \"%s\"", name));
        Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "CHANNEL", name, NULL);
        errno = ENOENT;
        return -1;
    }
    Tcl_DString path, external;
    const char *translated = Tcl_TranslateFileName(ip, name, &path);
    if (!translated) { errno = ENOENT; Tcl_DStringFree(&path); return -1; }
    const char *native = Tcl_UtfToExternalDString(NULL, translated, -1, &external);
    int fd;
    do { fd = open(native, flags | O_CLOEXEC, 0666); } while (fd < 0 && errno == EINTR);
    fd = above_stdio(fd);
    int error = errno;
    Tcl_DStringFree(&path);
    Tcl_DStringFree(&external);
    if (fd < 0) {
        errno = error;
        pipeline_posix_error(ip, flags == O_RDONLY ? "couldn't read file" : "couldn't write file", name);
    }
    return fd;
}

static Tcl_Size parse_pipeline(Tcl_Interp *ip, Tcl_Size argc, const char **argv,
                               const Tcl_Size *lengths, PipelineStage *stages, char **args,
                               int fds[PIPE_STREAMS], int *merge_error,
                               const char **literal_input, Tcl_Size *literal_length)
{
    Tcl_Size stage = 0, used = 0;
    stages[0].argv = args;
    for (Tcl_Size i = 0; i < argc; i++) {
        const char *word = argv[i], *operand = word;
        if (!word) goto bad_argument;
        Tcl_Size word_length = lengths ? lengths[i] : (Tcl_Size)strlen(word);
        if (strncmp(word, "<<", 2) && memchr(word, '\0', (size_t)word_length))
            goto bad_argument;
        if (!strcmp(word, "|") || !strcmp(word, "|&")) {
            if (args + used == stages[stage].argv) goto missing_stage;
            stages[stage].merge_error = word[1] == '&';
            args[used++] = NULL;
            stages[++stage].argv = args + used;
            continue;
        }
        if (!strncmp(word, "2>", 2)) operand++;
        if (*operand != '<' && *operand != '>') {
            args[used++] = (char *)word;
            continue;
        }
        int stream = *operand == '<' ? PIPE_INPUT : operand == word ? PIPE_OUTPUT : PIPE_ERROR;
        operand++;
        int literal = stream == PIPE_INPUT && *operand == '<';
        int append = stream != PIPE_INPUT && *operand == '>';
        if (literal || append) operand++;
        int both = stream == PIPE_OUTPUT && *operand == '&';
        if (both) operand++;
        int channel = !literal && !append && *operand == '@';
        if (channel) operand++;
        if (stream == PIPE_ERROR && channel && !strcmp(operand, "1")) {
            if (i != argc - 1) {
                pipeline_syntax(ip, "PIPESYNTAX", Tcl_ObjPrintf("must specify \"%s\" as last word in command", word));
                return -1;
            }
            close_fd(&fds[PIPE_ERROR]);
            *merge_error = 1;
            continue;
        }
        Tcl_Size operand_length = word_length - (operand - word);
        if (!operand_length) {
            if (++i == argc) {
                pipeline_syntax(ip, literal ? "PIPESYNTAX" : "SYNTAX",
                                Tcl_ObjPrintf("can't specify \"%s\" as last word in command", word));
                return -1;
            }
            operand = argv[i];
            if (!operand) goto bad_argument;
            operand_length = lengths ? lengths[i] : (Tcl_Size)strlen(operand);
        }
        close_fd(&fds[stream]);
        if (stream == PIPE_INPUT) {
            *literal_input = literal ? operand : NULL;
            *literal_length = operand_length;
        }
        if (literal) continue;
        if (memchr(operand, '\0', (size_t)operand_length)) goto bad_argument;
        int flags = stream == PIPE_INPUT ? O_RDONLY : O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC);
        fds[stream] = redirect_file(ip, operand, flags, channel);
        if (fds[stream] < 0) return -1;
        if (both) {
            close_fd(&fds[PIPE_ERROR]);
            fds[PIPE_ERROR] = fcntl(fds[stream], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
            if (fds[PIPE_ERROR] < 0) {
                pipeline_posix_error(ip, "could not redirect stderr", NULL);
                return -1;
            }
        }
    }
    if (args + used != stages[stage].argv) {
        args[used] = NULL;
        return stage + 1;
    }
missing_stage:
    pipeline_syntax(ip, "PIPESYNTAX", Tcl_NewStringObj("illegal use of | or |& in command", -1));
    return -1;
bad_argument:
    pipeline_syntax(ip, "SYNTAX", Tcl_NewStringObj("invalid null in command argument", -1));
    return -1;
}

static int spawn_with_path(pid_t *pid, const posix_spawn_file_actions_t *actions,
                           const posix_spawnattr_t *attrs, char **argv, Tcl_Size argc)
{
    int error = posix_spawnp(pid, argv[0], actions, attrs, argv, environ);
    if (error != ENOEXEC) return error;

    /* Tcl runs executable text files without a shebang through /bin/sh.
     * Only the file is interpreted by the shell; argv stays separate. */
    const char *path = strchr(argv[0], '/') ? NULL : getenv("PATH");
    if (!path && !strchr(argv[0], '/')) path = "/bin:/usr/bin";
    char *file = NULL;
    if (path) {
        size_t length = strlen(argv[0]);
        for (const char *dir = path; dir; ) {
            const char *colon = strchr(dir, ':');
            size_t prefix = colon ? (size_t)(colon - dir) : strlen(dir);
            if (prefix > SIZE_MAX - length - 2) return ENAMETOOLONG;
            file = malloc(prefix + length + 2);
            if (!file) return ENOMEM;
            memcpy(file, dir, prefix);
            if (prefix) file[prefix++] = '/';
            memcpy(file + prefix, argv[0], length + 1);
            struct stat info;
            if (stat(file, &info) == 0 && !S_ISDIR(info.st_mode) && access(file, X_OK) == 0)
                break;
            free(file);
            file = NULL;
            dir = colon ? colon + 1 : NULL;
        }
        if (!file) return ENOEXEC;
    }

    char **shell_argv = calloc((size_t)argc + 3, sizeof(*shell_argv));
    if (!shell_argv) { free(file); return ENOMEM; }
    shell_argv[0] = "/bin/sh";
    shell_argv[1] = "--";
    shell_argv[2] = file ? file : argv[0];
    memcpy(shell_argv + 3, argv + 1, (size_t)argc * sizeof(*argv));
    error = posix_spawn(pid, shell_argv[0], actions, attrs, shell_argv, environ);
    free(shell_argv);
    free(file);
    return error;
}

static int spawn_pipeline_stage(Tcl_Interp *ip, pid_t *pid, char **argv,
                                const int sources[PIPE_STREAMS])
{
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attrs;
    int error = posix_spawn_file_actions_init(&actions);
    if (error) goto failed;
    error = posix_spawnattr_init(&attrs);
    if (!error) {
        sigset_t defaults;
        sigemptyset(&defaults);
        sigaddset(&defaults, SIGPIPE);
        error = posix_spawnattr_setsigdefault(&attrs, &defaults);
        if (!error) error = posix_spawnattr_setflags(&attrs, POSIX_SPAWN_SETSIGDEF);
        for (int i = 0; i < PIPE_STREAMS && !error; i++)
            error = posix_spawn_file_actions_adddup2(&actions, sources[i], i);
        Tcl_DString path;
        Tcl_DStringInit(&path);
        const char *program = error ? NULL : Tcl_TranslateFileName(ip, argv[0], &path);
        if (!error && !program) error = ENOENT;
        if (!error) {
            Tcl_Size argc = 0;
            while (argv[argc]) argc++;
            Tcl_DString *storage = calloc((size_t)argc, sizeof(*storage));
            char **native = calloc((size_t)argc + 1, sizeof(*native));
            if (!storage || !native) error = ENOMEM;
            else {
                for (Tcl_Size i = 0; i < argc; i++)
                    native[i] = Tcl_UtfToExternalDString(NULL, i ? argv[i] : program, -1, &storage[i]);
                error = spawn_with_path(pid, &actions, &attrs, native, argc);
                for (Tcl_Size i = 0; i < argc; i++) Tcl_DStringFree(&storage[i]);
            }
            free(storage);
            free(native);
        }
        Tcl_DStringFree(&path);
        posix_spawnattr_destroy(&attrs);
    }
    posix_spawn_file_actions_destroy(&actions);
    if (!error) return 1;
failed:
    errno = error;
    pipeline_posix_error(ip, "couldn't execute", argv[0]);
    return 0;
}

static Tcl_Channel open_command_channel(Tcl_Interp *ip, Tcl_Size argc, const char **argv,
                                        const Tcl_Size *lengths, int flags)
{
    if (!ip || argc < 0 || (argc && !argv) ||
        (size_t)argc >= SIZE_MAX / sizeof(PipelineStage) ||
        (size_t)argc > (SIZE_MAX - sizeof(CommandPipe)) / sizeof(pid_t)) {
        errno = EINVAL;
        error_result(ip, "cannot create command pipeline");
        return NULL;
    }
    PipelineStage *stages = calloc((size_t)argc + 1, sizeof(*stages));
    char **args = calloc((size_t)argc + 1, sizeof(*args));
    Tcl_Channel result = NULL;
    CommandPipe *pipe = NULL;
    int fds[PIPE_STREAMS] = {-1, -1, -1};
    int merge_error = 0, previous = -1;
    const char *literal = NULL;
    Tcl_Size literal_length = 0;
    if (!stages || !args) goto setup_error;
    Tcl_Size count = parse_pipeline(ip, argc, argv, lengths, stages, args, fds, &merge_error,
                                    &literal, &literal_length);
    if (count < 0) goto cleanup;
    if (flags & TCL_ENFORCE_MODE) {
        const char *conflict = NULL;
        if ((flags & TCL_STDOUT) && fds[PIPE_OUTPUT] >= 0)
            conflict = "can't read output from command: standard output was redirected";
        else if ((flags & TCL_STDIN) && (fds[PIPE_INPUT] >= 0 || literal))
            conflict = "can't write input to command: standard input was redirected";
        if (conflict) {
            pipeline_syntax(ip, "BADREDIRECT", Tcl_NewStringObj(conflict, -1));
            goto cleanup;
        }
    }
    pipe = calloc(1, sizeof(*pipe) + (size_t)count * sizeof(*pipe->pids));
    if (!pipe) goto setup_error;
    pipe->reader = pipe->writer = pipe->errors = -1;
    if (literal) {
        fds[PIPE_INPUT] = pipeline_literal(ip, literal, literal_length);
        if (fds[PIPE_INPUT] < 0) goto cleanup;
    }
    int requests[] = {TCL_STDIN, TCL_STDOUT, TCL_STDERR};
    for (int i = 0; i < PIPE_STREAMS; i++) {
        if (fds[i] >= 0) continue;
        if (i == PIPE_ERROR && merge_error) {
            fds[i] = fcntl(fds[PIPE_OUTPUT], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
            if (fds[i] < 0) goto setup_error;
        } else if (flags & requests[i]) {
            if (i == PIPE_ERROR) {
                pipe->errors = temporary_command_file();
                if (pipe->errors < 0) goto setup_error;
                fds[i] = fcntl(pipe->errors, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
                if (fds[i] < 0) goto setup_error;
            } else {
                int endpoints[2];
                if (!command_pipe_pair(endpoints)) goto setup_error;
                fds[i] = endpoints[i];
                if (i == PIPE_INPUT) pipe->writer = endpoints[1];
                else pipe->reader = endpoints[0];
            }
        } else {
            static const char *const names[] = {"stdin", "stdout", "stderr"};
            Tcl_Channel standard = Tcl_GetStdChannel(requests[i]);
            if (standard) {
                fds[i] = dup_redirect(ip, standard, names[i], i != PIPE_INPUT);
                if (fds[i] < 0) goto cleanup;
            } else {
                fds[i] = above_stdio(open("/dev/null", (i == PIPE_INPUT ? O_RDONLY : O_WRONLY) | O_CLOEXEC));
                if (fds[i] < 0) goto setup_error;
            }
        }
    }
    for (Tcl_Size i = 0; i < count; i++) {
        int next[2] = {-1, -1};
        if (i < count - 1 && !command_pipe_pair(next)) goto setup_error;
        int output = next[1] >= 0 ? next[1] : fds[PIPE_OUTPUT];
        int sources[] = {previous >= 0 ? previous : fds[PIPE_INPUT], output,
                         stages[i].merge_error ? output : fds[PIPE_ERROR]};
        int ok = spawn_pipeline_stage(ip, &pipe->pids[i], stages[i].argv, sources);
        int error = errno;
        close_fd(&previous);
        close_fd(&next[1]);
        previous = next[0];
        if (!ok) { errno = error; goto cleanup; }
        pipe->count++;
        if (i == 0) close_fd(&fds[PIPE_INPUT]);
    }
    /* A half-closed endpoint's descriptor can be reused while its channel
     * name is still registered. Do not derive the name from that fd. */
    static _Thread_local unsigned long sequence;
    char name[64];
    snprintf(name, sizeof(name), "pipe%lu", ++sequence);
    int mode = (pipe->reader >= 0 ? TCL_READABLE : 0) | (pipe->writer >= 0 ? TCL_WRITABLE : 0);
    result = Tcl_CreateChannel(&commandtype, name, pipe, mode);
    if (!result) goto setup_error;
    pipe->channel = result;
    pipe = NULL;
    goto cleanup;
setup_error:
    pipeline_posix_error(ip, "cannot create command pipeline", NULL);
cleanup: {
        int error = errno;
        close_fd(&previous);
        for (int i = 0; i < PIPE_STREAMS; i++) close_fd(&fds[i]);
        if (pipe) {
            close_fd(&pipe->reader);
            close_fd(&pipe->writer);
            for (Tcl_Size i = 0; i < pipe->count; i++) kill(pipe->pids[i], SIGKILL);
            reap_command(pipe);
        }
        free(args);
        free(stages);
        errno = error;
    }
    return result;
}

Tcl_Channel Tcl_OpenCommandChannel(Tcl_Interp *ip, Tcl_Size argc, const char **argv, int flags)
{
    return open_command_channel(ip, argc, argv, NULL, flags);
}

Tcl_Channel Xtl_OpenPipeline(Tcl_Interp *ip, const char *list, Tcl_Size length, const char *mode)
{
    int flags, access, binary, at_end;
    if (parse_open_mode(ip, mode, &flags, &access, &binary, &at_end) != TCL_OK) return NULL;
    Tcl_Obj *words = Tcl_NewStringObj(list, length);
    Tcl_IncrRefCount(words);
    Tcl_Size count;
    Tcl_Obj **elements;
    Tcl_Channel result = NULL;
    if (Tcl_ListObjGetElements(ip, words, &count, &elements) == TCL_OK) {
        const char **argv = calloc((size_t)count + 1, sizeof(*argv));
        Tcl_Size *lengths = calloc((size_t)count + 1, sizeof(*lengths));
        if (!argv || !lengths) pipeline_posix_error(ip, "cannot create command pipeline", NULL);
        else {
            for (Tcl_Size i = 0; i < count; i++)
                argv[i] = Tcl_GetStringFromObj(elements[i], &lengths[i]);
            int command_flags = TCL_ENFORCE_MODE | TCL_STDERR |
                                ((access & TCL_READABLE) ? TCL_STDOUT : 0) |
                                ((access & TCL_WRITABLE) ? TCL_STDIN : 0);
            result = open_command_channel(ip, count, argv, lengths, command_flags);
        }
        free(argv);
        free(lengths);
    }
    Tcl_DecrRefCount(words);
    if (result && binary) Tcl_SetChannelOption(NULL, result, "-translation", "binary");
    return result;
}

int Xtl_PipelinePids(Tcl_Interp *ip, Tcl_Channel c)
{
    Tcl_Obj *result = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(result);
    int status = TCL_OK;
    if (c->type == &commandtype) {
        CommandPipe *pipe = c->data;
        for (Tcl_Size i = 0; i < pipe->count && status == TCL_OK; i++)
            status = Tcl_ListObjAppendElement(ip, result, Tcl_NewWideIntObj(pipe->pids[i]));
    }
    if (status == TCL_OK) Tcl_SetObjResult(ip, result);
    Tcl_DecrRefCount(result);
    return status;
}
void Tcl_RegisterChannel(Tcl_Interp *ip, Tcl_Channel ch) {
    if (!ch || ch->closing) return;
    init_std();
    if (ip) for (Registration *r = ch->registrations; r; r = r->next) if (r->interp == ip) return;
    InterpChannels *owner = NULL;
    if (ip) {
        owner = Tcl_GetAssocData(ip, channel_assoc_key, NULL);
        if (!owner) {
            owner = calloc(1, sizeof(*owner));
            if (!owner) return;
            Tcl_SetAssocData(ip, channel_assoc_key, delete_interp_channels, owner);
        }
    }
    Registration *r = malloc(sizeof(*r));
    if (!r) return;
    r->interp = ip; r->channel = ch; r->owner = owner;
    Registration **head = owner ? &owner->head : &unowned;
    r->ownerNext = *head;
    *head = r;
    r->next = ch->registrations; ch->registrations = r; ch->refs++;
}
int Tcl_IsChannelRegistered(Tcl_Interp *ip, Tcl_Channel ch) {
    if (!ch) return 0;
    for (Registration *r = ch->registrations; r; r = r->next) if (r->interp == ip) return 1;
    return 0;
}
int Tcl_IsChannelShared(Tcl_Channel ch) { return ch && ch->refs > 1; }
int Tcl_IsStandardChannel(Tcl_Channel ch) {
    return ch && (stdch[0] == ch || stdch[1] == ch || stdch[2] == ch);
}
Tcl_Channel Tcl_GetChannel(Tcl_Interp *ip, const char *name, int *mode) {
    if (!name) { errno = EINVAL; error_result(ip, "channel"); return NULL; }
    init_std();
    for (int i = 0; i < 3; i++) {
        static const char *names[] = {"stdin", "stdout", "stderr"};
        if (!strcmp(name, names[i]) && stdch[i]) {
            if (mode) *mode = stdch[i]->mode;
            return stdch[i];
        }
    }
    InterpChannels *owner = ip ? Tcl_GetAssocData(ip, channel_assoc_key, NULL) : NULL;
    for (Registration *r = ip ? (owner ? owner->head : NULL) : unowned; r; r = r->ownerNext)
        if (r->channel->name && !strcmp(name, r->channel->name)) {
            if (mode) *mode = r->channel->mode;
            return r->channel;
        }
    errno = ENOENT; error_result(ip, name); return NULL;
}
int Tcl_GetChannelNamesEx(Tcl_Interp *ip, const char *pattern) {
    static const char *const names[] = {"stdin", "stdout", "stderr"};
    Tcl_Obj *list = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(list);
    init_std();
    int status = TCL_OK;
    for (int i = 0; i < 3 && status == TCL_OK; i++)
        if (stdch[i] && (!pattern || Tcl_StringMatch(names[i], pattern)))
            status = Tcl_ListObjAppendElement(ip, list, Tcl_NewStringObj(names[i], -1));
    InterpChannels *owner = Tcl_GetAssocData(ip, channel_assoc_key, NULL);
    for (Registration *r = owner ? owner->head : NULL; r && status == TCL_OK; r = r->ownerNext) {
        const char *name = r->channel->name;
        if (!name || (pattern && !Tcl_StringMatch(name, pattern))) continue;
        int duplicate = 0;
        for (int i = 0; i < 3; i++)
            if (stdch[i] && !strcmp(name, names[i])) duplicate = 1;
        if (!duplicate) status = Tcl_ListObjAppendElement(ip, list, Tcl_NewStringObj(name, -1));
    }
    if (status == TCL_OK) Tcl_SetObjResult(ip, list);
    Tcl_DecrRefCount(list);
    return status;
}
int Tcl_GetChannelNames(Tcl_Interp *ip) { return Tcl_GetChannelNamesEx(ip, NULL); }
void *Tcl_GetChannelInstanceData(Tcl_Channel c) { return c->data; }
const Tcl_ChannelType *Tcl_GetChannelType(Tcl_Channel c) { return c->type; }
const char *Tcl_GetChannelName(Tcl_Channel c) { return c->name; }
int Tcl_GetChannelMode(Tcl_Channel c) { return c->mode; }
int Tcl_GetChannelHandle(Tcl_Channel c, int direction, void **out) {
    if (!c || !out || !(c->mode & direction) || !c->type->getHandleProc) { errno = EINVAL; return TCL_ERROR; }
    return c->type->getHandleProc(c->data, direction, out);
}
int Tcl_GetOpenFile(Tcl_Interp *ip, const char *name, int write, int check, void **out) {
    (void)check;
    Tcl_Channel c = Tcl_GetChannel(ip, name, NULL);
    void *handle;
    if (!c || !out || Tcl_GetChannelHandle(c, write ? TCL_WRITABLE : TCL_READABLE, &handle) != TCL_OK) {
        errno = EBADF; error_result(ip, name); return TCL_ERROR;
    }
    if (Tcl_Flush(c) != TCL_OK) { error_result(ip, name); return TCL_ERROR; }
    if (Tcl_InputBuffered(c) && Tcl_Seek(c, 0, SEEK_CUR) < 0) {
        error_result(ip, name);
        return TCL_ERROR;
    }
    FILE **stream = &c->stream[!!write];
    if (!*stream) {
        int fd = fcntl((int)(intptr_t)handle, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
        if (fd < 0) { error_result(ip, name); return TCL_ERROR; }
        const char *mode = c->type != &commandtype && c->mode == (TCL_READABLE | TCL_WRITABLE)
                            ? "r+" : write ? "w" : "r";
        *stream = fdopen(fd, mode);
        if (!*stream) { int e = errno; close(fd); errno = e; error_result(ip, name); return TCL_ERROR; }
        setvbuf(*stream, NULL, _IONBF, 0);
    }
    *out = *stream; return TCL_OK;
}
int Tcl_CloseEx(Tcl_Interp *ip, Tcl_Channel c, int flags) {
    if (!c || c->closing || (c->refs && !flags)) {
        errno = EINVAL; error_result(ip, "close"); return TCL_ERROR;
    }
    if (synchronous_copy(c)) { errno = EBUSY; error_result(ip, "close"); return TCL_ERROR; }
    if (flags) {
        if (flags != TCL_CLOSE_READ && flags != TCL_CLOSE_WRITE) {
            if (ip) Tcl_SetObjResult(ip, Tcl_ObjPrintf(
                "double-close of channels not supported by %ss", c->type->typeName));
            errno = EINVAL;
            return TCL_ERROR;
        }
        if (!(c->mode & flags)) {
            if (ip) Tcl_SetObjResult(ip, Tcl_ObjPrintf(
                "Half-close of %s-side not possible, side not opened or already closed",
                flags == TCL_CLOSE_READ ? "read" : "write"));
            errno = EINVAL;
            return TCL_ERROR;
        }
        if (c->type == &filetype || !c->type->close2Proc) {
            if (ip) Tcl_ResetResult(ip);
            errno = ENOTSUP;
            return TCL_ERROR;
        }
        cancel_copies(c, NULL, flags);
        int error = 0, close_error = 0;
        if (flags == TCL_CLOSE_WRITE) {
            int status = flush_channel(c);
            if (status < 0) error = errno;
            else if (!status) c->write_half_pending = 1;
        }
        if (!c->write_half_pending || flags == TCL_CLOSE_READ) {
            int index = flags == TCL_CLOSE_WRITE;
            if (c->stream[index]) {
                fclose(c->stream[index]);
                c->stream[index] = NULL;
            }
            close_error = c->type->close2Proc(c->data, ip, flags);
            if (!error) error = close_error;
        }
        if (!close_error || c->type == &commandtype) c->mode &= ~flags;
        if (!(c->mode & TCL_READABLE)) {
            c->input.start = c->input.end = 0;
            c->blocked = 0;
        }
        update_channel_watch(c);
        if (error) {
            errno = error;
            if (ip) {
                const char *message = Tcl_PosixError(ip);
                Tcl_SetObjResult(ip, Tcl_NewStringObj(message, -1));
            }
            return TCL_ERROR;
        }
        if (ip) Tcl_ResetResult(ip);
        return TCL_OK;
    }
    c->closing = 1;
    clear_channel_events(c);
    cancel_copies(c, NULL, TCL_READABLE | TCL_WRITABLE);
    for (int i = 0; i < 3; i++) if (stdch[i] == c) stdch[i] = NULL;
    cancel_drain(c);
    if (c->type == &commandtype) {
        CommandPipe *pipe = c->data;
        if (c->nonblocking || (ip && Tcl_InterpDeleted(ip))) {
            pipe->detached_output = c->output;
            c->output = (ChannelBuffer){0};
            return finish_close(ip, c, 0);
        }
        if (c->stream[0]) { fclose(c->stream[0]); c->stream[0] = NULL; }
        command_close(pipe, NULL, TCL_CLOSE_READ);
    }
    int e = c->flush_error;
    if ((c->mode & TCL_WRITABLE) || c->write_half_pending) {
        int status = flush_output(c);
        if (!status && !e) {
            c->flush_timer = Tcl_CreateTimerHandler(1, drain_output, c);
            return TCL_OK;
        }
        if (status <= 0 && !e) e = errno;
    }
    return finish_close(ip, c, e);
}

static int finish_close(Tcl_Interp *ip, Tcl_Channel c, int e) {
    for (int i = 0; i < 2; i++) if (c->stream[i]) fclose(c->stream[i]);
    Tcl_Interp *close_interp = (e && c->type == &commandtype) ? NULL : ip;
    int close_error = c->type->close2Proc ? c->type->close2Proc(c->data, close_interp, 0) : 0;
    if (!e) e = close_error;
    Tcl_FreeEncoding(c->encoding);
    free(c->input.bytes);
    free(c->output.bytes);
    free(c->name);
    c->destroyed = 1;
    if (!c->active_notify) free(c);
    if (e < 0) { errno = TCL_ERROR; return TCL_ERROR; }
    if (e) {
        errno = e;
        if (ip) {
            const char *message = Tcl_PosixError(ip);
            Tcl_SetObjResult(ip, Tcl_NewStringObj(message, -1));
        }
        return TCL_ERROR;
    }
    return TCL_OK;
}
static int detach_channel(Tcl_Interp *ip, Tcl_Channel c, int close_unowned) {
    if (!c) return TCL_ERROR;
    if (synchronous_copy(c)) { errno = EBUSY; error_result(ip, "unregister"); return TCL_ERROR; }
    Registration **p = &c->registrations;
    while (*p && (*p)->interp != ip) p = &(*p)->next;
    if (!*p) { errno = EINVAL; error_result(ip, "unregister"); return TCL_ERROR; }
    Registration *r = *p; *p = r->next;
    Registration **owner = r->owner ? &r->owner->head : &unowned;
    while (*owner != r) owner = &(*owner)->ownerNext;
    *owner = r->ownerNext;
    free(r); c->refs--;
    clear_interp_events(c, ip);
    cancel_copies(c, ip, TCL_READABLE | TCL_WRITABLE);
    return c->refs || !close_unowned ? TCL_OK : Tcl_Close(ip, c);
}
int Tcl_UnregisterChannel(Tcl_Interp *ip, Tcl_Channel c) { return detach_channel(ip, c, 1); }
int Tcl_DetachChannel(Tcl_Interp *ip, Tcl_Channel c) { return detach_channel(ip, c, 0); }

static size_t buffered(const ChannelBuffer *b) { return b->end - b->start; }

static int reserve(ChannelBuffer *b, size_t extra) {
    if (extra <= b->capacity - b->end) return 1;
    size_t used = buffered(b);
    if (extra > PTRDIFF_MAX - used) { errno = EOVERFLOW; return 0; }
    if (extra > b->capacity - used) {
        size_t capacity = b->capacity <= PTRDIFF_MAX / 2 ? b->capacity * 2 : PTRDIFF_MAX;
        if (capacity < used + extra) capacity = used + extra;
        char *bytes = realloc(b->bytes, capacity);
        if (!bytes) return 0;
        b->bytes = bytes;
        b->capacity = capacity;
    }
    if (used) memmove(b->bytes, b->bytes + b->start, used);
    b->start = 0;
    b->end = used;
    return 1;
}

static void consume(ChannelBuffer *b, size_t size) {
    b->start += size;
    if (b->start == b->end) b->start = b->end = 0;
}

static int check_io(Tcl_Channel c, int mode) {
    if (!c || !(c->mode & mode) ||
        (mode == TCL_READABLE ? !c->type->inputProc : !c->type->outputProc)) {
        errno = EBADF;
        return 0;
    }
    if (mode == TCL_READABLE ? c->read_copy != NULL : c->write_copy != NULL) {
        errno = EBUSY;
        return 0;
    }
    return 1;
}

static int would_block(void) { return errno == EAGAIN || errno == EWOULDBLOCK; }

/* Shallow driver I/O, shared by raw and translated operations. */
static int driver_read(Tcl_Channel c, char *bytes, int length) {
    int err, count;
    do {
        err = EIO;
        count = c->type->inputProc(c->data, bytes, length, &err);
    } while (count < 0 && err == EINTR);
    if (count < 0) errno = err ? err : EIO;
    if (count > length) { errno = EIO; return -1; }
    return count;
}

static int fill_input(Tcl_Channel c, size_t offset) {
    while (offset >= buffered(&c->input)) {
        if (c->physical_eof) return 0;
        if (!reserve(&c->input, (size_t)c->buffer_size)) return -1;
        int n = driver_read(c, c->input.bytes + c->input.end, c->buffer_size);
        if (n < 0) {
            c->blocked = c->nonblocking && would_block();
            return -1;
        }
        if (!n) { c->physical_eof = 1; return 0; }
        c->input.end += (size_t)n;
    }
    return 1;
}

static int flush_output(Tcl_Channel c) {
    while (buffered(&c->output)) {
        size_t available = buffered(&c->output);
        int length = available > INT_MAX ? INT_MAX : (int)available;
        int err = EIO;
        int n = c->type->outputProc(c->data, c->output.bytes + c->output.start, length, &err);
        if (n > 0 && n <= length) { consume(&c->output, (size_t)n); continue; }
        if (n < 0 && err == EINTR) continue;
        errno = n < 0 && err ? err : EIO;
        if (c->nonblocking && would_block()) return 0;
        c->output.start = c->output.end = 0;
        return -1;
    }
    int err = c->type->flushProc ? c->type->flushProc(c->data) : 0;
    if (err) { errno = err; return -1; }
    return 1;
}

static void drain_output(void *data) {
    Tcl_Channel c = data;
    c->flush_timer = NULL;
    int restore = !c->nonblocking;
    int status = set_blocking(c, 1) ? flush_output(c) : -1;
    int err = errno;
    if (restore) set_blocking(c, 0);
    if (status == 0) c->flush_timer = Tcl_CreateTimerHandler(1, drain_output, c);
    else if (c->closing) finish_close(NULL, c, status < 0 ? err : 0);
    else {
        if (c->write_half_pending) {
            c->write_half_pending = 0;
            if (c->stream[1]) { fclose(c->stream[1]); c->stream[1] = NULL; }
            int close_error = c->type->close2Proc(c->data, NULL, TCL_CLOSE_WRITE);
            if (status > 0) err = close_error;
        } else if (status > 0) err = 0;
        if (err) c->flush_error = err;
    }
}

static void cancel_drain(Tcl_Channel c) {
    if (!c->flush_timer) return;
    Tcl_DeleteTimerHandler(c->flush_timer);
    c->flush_timer = NULL;
}

static int flush_channel(Tcl_Channel c) {
    if (c->flush_error) { errno = c->flush_error; c->flush_error = 0; return -1; }
    cancel_drain(c);
    int status = flush_output(c);
    if (status == 0 && !c->closing && !c->write_copy)
        c->flush_timer = Tcl_CreateTimerHandler(1, drain_output, c);
    return status;
}

int Tcl_Flush(Tcl_Channel c) {
    if (!c) { errno = EINVAL; return TCL_ERROR; }
    if (c->write_copy) { errno = EBUSY; return TCL_ERROR; }
    return (c->mode & TCL_WRITABLE) && flush_channel(c) < 0 ? TCL_ERROR : TCL_OK;
}

static int begin_read(Tcl_Channel c) {
    if (buffered(&c->output) && c->type->wideSeekProc && !c->write_copy) {
        int err = 0;
        if (c->type->wideSeekProc(c->data, 0, SEEK_CUR, &err) >= 0 && flush_channel(c) < 0)
            return 0;
    }
    c->blocked = 0;
    c->eof = 0;
    c->physical_eof = 0;
    return 1;
}

/* A cursor can examine raw input without consuming it. In particular gets
 * commits only a complete line when the driver would otherwise block. */
typedef struct { size_t offset; int skip_lf; } InputCursor;

static int input_unit(Tcl_Channel c, size_t offset, int text, char bytes[8], size_t *raw_size) {
    int status = fill_input(c, offset);
    if (status <= 0) return status;
    unsigned char first = c->input.bytes[c->input.start + offset];
    if (c->in_eofchar && first == c->in_eofchar) return 0;
    if (!text) {
        *raw_size = 1;
        bytes[0] = (char)first;
        return 1;
    }

    Tcl_EncodingState state = NULL;
    const int flags = profile_flags[c->profile] | TCL_ENCODING_CHAR_LIMIT | TCL_ENCODING_NO_TERMINATE;
    for (size_t needed = 1; needed <= 8; needed++) {
        if (needed > 1) {
            status = fill_input(c, offset + needed - 1);
            if (status < 0) return -1;
        }
        size_t available = buffered(&c->input) - offset;
        if (available > 8) available = 8;
        Tcl_Size raw, written, chars = 1;
        int rc = Tcl_ExternalToUtfEx(NULL, c->encoding, c->input.bytes + c->input.start + offset,
                     (Tcl_Size)available, flags | (status == 0 ? TCL_ENCODING_END : 0),
                     &state, bytes, 8, &raw, &written, &chars);
        if (rc == TCL_CONVERT_MULTIBYTE && status != 0) {
            needed = available;
            continue;
        }
        if (rc != TCL_OK || !raw || !written) break;
        *raw_size = (size_t)raw;
        return (int)written;
    }
    errno = EILSEQ;
    return -1;
}

static int newline_ahead(Tcl_Channel c, size_t offset, int text, int wait, size_t *raw_size)
{
    /* The supported encodings all use ASCII LF or a native UTF-16 code unit. */
    const uint16_t lf = '\n';
    const char ascii_lf = '\n';
    int unicode = text && Tcl_GetEncodingNulLength(c->encoding) == 2;
    const void *bytes = unicode ? (const void *)&lf : (const void *)&ascii_lf;
    size_t width = unicode ? sizeof(lf) : 1;
    if (c->in_eofchar == '\n') return 0;
    if (offset + width > buffered(&c->input)) {
        if (!wait) return -2;
        int status = fill_input(c, offset + width - 1);
        if (status <= 0) return status;
    }
    if (memcmp(c->input.bytes + c->input.start + offset, bytes, width)) return 0;
    *raw_size = width;
    return 1;
}

static int translated_unit(Tcl_Channel c, InputCursor *cursor, int text, char bytes[8]) {
    size_t raw;
    int n = input_unit(c, cursor->offset, text, bytes, &raw);
    if (n <= 0) return n;
    if (cursor->skip_lf) {
        cursor->skip_lf = 0;
        if (n == 1 && bytes[0] == '\n') {
            cursor->offset += raw;
            n = input_unit(c, cursor->offset, text, bytes, &raw);
            if (n <= 0) return n;
        }
    }
    if (n == 1 && bytes[0] == '\r' && c->in_translation != TR_LF) {
        if (c->in_translation == TR_CR) bytes[0] = '\n';
        else {
            size_t next_raw;
            size_t next_offset = cursor->offset + raw;
            int next = newline_ahead(c, next_offset, text, c->in_translation == TR_CRLF, &next_raw);
            if (next == -1) return -1;
            if (next == -2) cursor->skip_lf = 1;
            if (next == 1) {
                raw += next_raw;
                bytes[0] = '\n';
            }
            if (c->in_translation == TR_AUTO) bytes[0] = '\n';
        }
    }
    cursor->offset += raw;
    return n;
}

static void commit_read(Tcl_Channel c, const InputCursor *cursor, int status) {
    consume(&c->input, cursor->offset);
    c->skip_lf = cursor->skip_lf;
    c->eof = status == 0;
    update_channel_watch(c);
}

Tcl_Size Tcl_ReadRaw(Tcl_Channel c, char *buf, Tcl_Size n) {
    if (!check_io(c, TCL_READABLE)) return -1;
    if (n < 0 || (!buf && n)) { errno = EINVAL; return -1; }
    if (!n) return 0;
    c->blocked = 0;
    c->skip_lf = 0;
    size_t used = buffered(&c->input);
    if (used) {
        if (used > (size_t)n) used = (size_t)n;
        memcpy(buf, c->input.bytes + c->input.start, used);
        consume(&c->input, used);
        c->eof = 0;
        update_channel_watch(c);
        return (Tcl_Size)used;
    }
    int count = driver_read(c, buf, n > INT_MAX ? INT_MAX : (int)n);
    c->blocked = count < 0 && c->nonblocking && would_block();
    c->eof = count == 0;
    return c->blocked ? 0 : count;
}

Tcl_Size Tcl_Read(Tcl_Channel c, char *buf, Tcl_Size n) {
    if (!check_io(c, TCL_READABLE)) return -1;
    if (n < 0 || (!buf && n)) { errno = EINVAL; return -1; }
    if (!n) return 0;
    if (!begin_read(c)) return -1;
    InputCursor cursor = {0, c->skip_lf};
    Tcl_Size count = 0;
    int status = 1;
    while (count < n) {
        if (c->in_translation == TR_LF && !c->in_eofchar && !cursor.skip_lf) {
            status = fill_input(c, 0);
            if (status <= 0) break;
            size_t step = buffered(&c->input);
            if (step > (size_t)(n - count)) step = (size_t)(n - count);
            memcpy(buf + count, c->input.bytes + c->input.start, step);
            consume(&c->input, step);
            count += (Tcl_Size)step;
        } else {
            char bytes[8];
            status = translated_unit(c, &cursor, 0, bytes);
            if (status <= 0) break;
            buf[count++] = bytes[0];
            commit_read(c, &cursor, status);
            cursor.offset = 0;
        }
    }
    commit_read(c, &cursor, status);
    return status < 0 && !c->blocked ? -1 : count;
}

static int byte_encoding(Tcl_Channel c) {
    return !strcmp(Tcl_GetEncodingName(c->encoding), "iso8859-1");
}

int Xtl_ChannelIsBinary(Tcl_Channel c) {
    return byte_encoding(c) &&
        (!(c->mode & TCL_READABLE) || (c->in_translation == TR_LF && !c->in_eofchar)) &&
        (!(c->mode & TCL_WRITABLE) || c->out_translation == TR_LF);
}

static Tcl_Size read_object(Tcl_Channel c, Tcl_Obj *obj, Tcl_Size max, int append, int line) {
    if (max < -1) { errno = EINVAL; return -1; }
    if (!max) {
        if (!append) Tcl_SetStringObj(obj, "", 0);
        return 0;
    }
    if (!begin_read(c)) return -1;
    Tcl_DString value;
    Tcl_DStringInit(&value);
    InputCursor cursor = {0, c->skip_lf};
    int binary = !line && byte_encoding(c) && c->in_translation == TR_LF;
    Tcl_Size count = 0;
    int status = 1;
    while (max < 0 || count < max) {
        char bytes[8];
        status = translated_unit(c, &cursor, !binary, bytes);
        if (status <= 0 || (line && status == 1 && bytes[0] == '\n')) break;
        int size_limit = binary ? INT_MAX / 2 : INT_MAX;
        if (Tcl_DStringLength(&value) > size_limit - status) {
            status = -1;
            errno = EOVERFLOW;
            break;
        }
        Tcl_DStringAppend(&value, bytes, status);
        count++;
        if (!line) {
            commit_read(c, &cursor, status);
            cursor.offset = 0;
        }
    }
    int err = errno;
    if (!(line && status < 0)) commit_read(c, &cursor, status);
    if (!line || status >= 0) {
        if (binary && !append)
            Tcl_SetByteArrayObj(obj, (const unsigned char *)Tcl_DStringValue(&value), Tcl_DStringLength(&value));
        else if (append)
            Tcl_AppendToObj(obj, Tcl_DStringValue(&value), Tcl_DStringLength(&value));
        else
            Tcl_SetStringObj(obj, Tcl_DStringValue(&value), Tcl_DStringLength(&value));
    }
    Tcl_DStringFree(&value);
    errno = status == 0 ? 0 : err;
    if (line && (status < 0 || (status == 0 && !count))) return -1;
    return status < 0 && !c->blocked ? -1 : count;
}

Tcl_Size Tcl_ReadChars(Tcl_Channel c, Tcl_Obj *obj, Tcl_Size n, int append) {
    return check_io(c, TCL_READABLE) ? read_object(c, obj, n, append, 0) : -1;
}

Tcl_Size Tcl_GetsObj(Tcl_Channel c, Tcl_Obj *obj) {
    return check_io(c, TCL_READABLE) ? read_object(c, obj, -1, 1, 1) : -1;
}

Tcl_Size Tcl_Gets(Tcl_Channel c, Tcl_DString *line) {
    Tcl_Obj *obj = Tcl_NewObj();
    Tcl_IncrRefCount(obj);
    Tcl_Size n = Tcl_GetsObj(c, obj);
    if (n >= 0) {
        Tcl_Size length;
        const char *bytes = Tcl_GetStringFromObj(obj, &length);
        Tcl_DStringAppend(line, bytes, length);
    }
    Tcl_DecrRefCount(obj);
    return n;
}

Tcl_Size Tcl_Ungets(Tcl_Channel c, const char *bytes, Tcl_Size n, int tail) {
    if (!check_io(c, TCL_READABLE)) return -1;
    if (n < 0 || (!bytes && n)) { errno = EINVAL; return -1; }
    if (!n) return 0;
    ChannelBuffer *b = &c->input;
    if (!reserve(b, (size_t)n)) return -1;
    if (!tail) memmove(b->bytes + b->start + n, b->bytes + b->start, buffered(b));
    memcpy(b->bytes + (tail ? b->end : b->start), bytes, (size_t)n);
    b->end += (size_t)n;
    c->eof = c->physical_eof = c->blocked = c->skip_lf = 0;
    update_channel_watch(c);
    return n;
}

static long long driver_seek(Tcl_Channel c, long long offset, int mode) {
    if (!c->type->wideSeekProc) { errno = ESPIPE; return -1; }
    int err = EIO;
    long long pos = c->type->wideSeekProc(c->data, offset, mode, &err);
    if (pos < 0) errno = err ? err : EIO;
    return pos;
}

static void reset_input(Tcl_Channel c) {
    c->input.start = c->input.end = 0;
    c->eof = c->physical_eof = c->blocked = c->skip_lf = 0;
    update_channel_watch(c);
}

static int begin_write(Tcl_Channel c) {
    if (c->flush_error) { errno = c->flush_error; c->flush_error = 0; return 0; }
    size_t unread = buffered(&c->input);
    if (unread) {
        int saved = errno;
        if (driver_seek(c, -(long long)unread, SEEK_CUR) >= 0) reset_input(c);
        else if (errno != ESPIPE) return 0;
        errno = saved;
    }
    return 1;
}

static int queue_output(Tcl_Channel c, const char *src, size_t n) {
    ChannelBuffer *b = &c->output;
    while (n) {
        size_t used = buffered(b);
        size_t step = used < (size_t)c->buffer_size ? (size_t)c->buffer_size - used : n;
        if (step > n) step = n;
        if (!reserve(b, step)) return 0;
        memcpy(b->bytes + b->end, src, step);
        b->end += step;
        src += step;
        n -= step;
        if (buffered(b) >= (size_t)c->buffer_size && !c->flush_timer && flush_channel(c) < 0)
            return 0;
    }
    return 1;
}

static int encode_output(Tcl_Channel c, const char *src, Tcl_Size left, int text,
                         Tcl_Size *produced) {
    if (!text) {
        if (left > PTRDIFF_MAX - *produced) { errno = EOVERFLOW; return 0; }
        *produced += left;
        return queue_output(c, src, (size_t)left);
    }
    while (left) {
        char bytes[4096];
        Tcl_Size used, written;
        int rc = Tcl_UtfToExternalEx(NULL, c->encoding, src, left,
                 profile_flags[c->profile] | TCL_ENCODING_NO_TERMINATE,
                 NULL, bytes, sizeof(bytes), &used, &written, NULL);
        if (written > PTRDIFF_MAX - *produced) { errno = EOVERFLOW; return 0; }
        *produced += written;
        if (!queue_output(c, bytes, (size_t)written)) return 0;
        if (rc != TCL_OK && (rc != TCL_CONVERT_NOSPACE || !used)) { errno = EILSEQ; return 0; }
        src += used;
        left -= used;
    }
    return 1;
}

static Tcl_Size write_data(Tcl_Channel c, const char *src, Tcl_Size n, int text, int finish) {
    if (!src && n) { errno = EINVAL; return -1; }
    if (n < 0) n = (Tcl_Size)strlen(src);
    if (!n) return 0;
    if (!begin_write(c)) return -1;
    int line = c->buffering == BUFFER_LINE && memchr(src, '\n', (size_t)n);
    Tcl_Size produced = 0;
    if (c->out_translation == TR_LF) {
        if (!encode_output(c, src, n, text, &produced)) return -1;
    } else {
        const char *eol = c->out_translation == TR_CR ? "\r" : "\r\n";
        Tcl_Size eollen = c->out_translation == TR_CR ? 1 : 2;
        Tcl_Size left = n;
        while (left) {
            const char *newline = memchr(src, '\n', (size_t)left);
            Tcl_Size step = newline ? newline - src : left;
            if (!encode_output(c, src, step, text, &produced)) return -1;
            if (!newline) break;
            if (!encode_output(c, eol, eollen, text, &produced)) return -1;
            src = newline + 1;
            left -= step + 1;
        }
    }
    if (finish && (c->buffering == BUFFER_NONE || line) && flush_channel(c) < 0) return -1;
    return text ? produced : n;
}

Tcl_Size Tcl_WriteRaw(Tcl_Channel c, const char *buf, Tcl_Size n) {
    if (!check_io(c, TCL_WRITABLE)) return -1;
    if (!buf && n) { errno = EINVAL; return -1; }
    if (n < 0) n = (Tcl_Size)strlen(buf);
    if (!n) return 0;
    if (!begin_write(c) || (buffered(&c->output) && flush_channel(c) <= 0)) return -1;
    int err = EIO;
    int length = n > INT_MAX ? INT_MAX : (int)n;
    int count = c->type->outputProc(c->data, buf, length, &err);
    if (count < 0 || count > length) { errno = count < 0 && err ? err : EIO; return -1; }
    return count;
}

Tcl_Size Tcl_Write(Tcl_Channel c, const char *buf, Tcl_Size n) {
    return check_io(c, TCL_WRITABLE) ? write_data(c, buf, n, 0, 1) : -1;
}

Tcl_Size Tcl_WriteChars(Tcl_Channel c, const char *buf, Tcl_Size n) {
    return check_io(c, TCL_WRITABLE) ? write_data(c, buf, n, 1, 1) : -1;
}

Tcl_Size Tcl_WriteObj(Tcl_Channel c, Tcl_Obj *obj) {
    if (!check_io(c, TCL_WRITABLE)) return -1;
    Tcl_Size n;
    const char *bytes = Tcl_GetStringFromObj(obj, &n);
    return write_data(c, bytes, n, 1, 1);
}

int Tcl_Eof(Tcl_Channel c) { return c && c->eof; }
int Tcl_InputBlocked(Tcl_Channel c) { return c && c->nonblocking && c->blocked; }
int Tcl_InputBuffered(Tcl_Channel c) {
    size_t n = c && (c->mode & TCL_READABLE) ? buffered(&c->input) : 0;
    return n > INT_MAX ? INT_MAX : (int)n;
}
int Tcl_OutputBuffered(Tcl_Channel c) {
    size_t n = c && (c->mode & TCL_WRITABLE) ? buffered(&c->output) : 0;
    return n > INT_MAX ? INT_MAX : (int)n;
}
Tcl_Size Tcl_GetChannelBufferSize(Tcl_Channel c) { return c->buffer_size; }
void Tcl_SetChannelBufferSize(Tcl_Channel c, Tcl_Size size) {
    c->buffer_size = size < 1 ? 1 : size > 1048576 ? 1048576 : (int)size;
}

long long Tcl_Seek(Tcl_Channel c, long long offset, int mode) {
    if (!c || !c->type->wideSeekProc) { errno = ESPIPE; return -1; }
    if (c->read_copy || c->write_copy) { errno = EBUSY; return -1; }
    if (buffered(&c->output) && flush_channel(c) <= 0) return -1;
    if (mode == SEEK_CUR) {
        long long unread = (long long)buffered(&c->input);
        if (offset < LLONG_MIN + unread) { errno = EOVERFLOW; return -1; }
        offset -= unread;
    }
    long long pos = driver_seek(c, offset, mode);
    if (pos >= 0) reset_input(c);
    return pos;
}

long long Tcl_Tell(Tcl_Channel c) {
    if (!c) { errno = EINVAL; return -1; }
    if (c->read_copy || c->write_copy) { errno = EBUSY; return -1; }
    long long pos = driver_seek(c, 0, SEEK_CUR);
    if (pos < 0) return -1;
    long long queued = (long long)buffered(&c->output);
    pos -= (long long)buffered(&c->input);
    if (pos < 0 || pos > LLONG_MAX - queued) { errno = EOVERFLOW; return -1; }
    return pos + queued;
}

int Tcl_TruncateChannel(Tcl_Channel c, long long n) {
    if (!c || !(c->mode & TCL_WRITABLE) || !c->type->truncateProc || n < 0) {
        errno = EINVAL; return TCL_ERROR;
    }
    if (c->read_copy || c->write_copy) { errno = EBUSY; return TCL_ERROR; }
    if ((buffered(&c->input) && Tcl_Seek(c, 0, SEEK_CUR) < 0) ||
        (buffered(&c->output) && flush_channel(c) <= 0)) return TCL_ERROR;
    int err = c->type->truncateProc(c->data, n);
    if (err) { errno = err; return TCL_ERROR; }
    return TCL_OK;
}

static int set_blocking(Tcl_Channel c, int nonblocking) {
    if (c->nonblocking == nonblocking) return 1;
    if (c->type->blockModeProc) {
        int err = c->type->blockModeProc(c->data,
                  nonblocking ? TCL_MODE_NONBLOCKING : TCL_MODE_BLOCKING);
        if (err) { errno = err; return 0; }
    }
    c->nonblocking = nonblocking;
    return 1;
}

enum { OPT_BLOCKING, OPT_BUFFERING, OPT_BUFFERSIZE, OPT_ENCODING, OPT_EOFCHAR,
       OPT_PROFILE, OPT_TRANSLATION, OPT_COUNT };
static const char *const options[] = {
    "-blocking", "-buffering", "-buffersize", "-encoding", "-eofchar",
    "-profile", "-translation", NULL
};

static int option_index(const char *name) {
    if (!name || !*name) return -1;
    size_t length = strlen(name);
    int match = -1;
    for (int i = 0; i < OPT_COUNT; i++) {
        if (!strcmp(options[i], name)) return i;
        if (!strncmp(options[i], name, length)) {
            if (match >= 0) return -1;
            match = i;
        }
    }
    return match;
}

static int bad_option(Tcl_Interp *ip, const char *name) {
    errno = EINVAL;
    if (ip) {
        Tcl_DString message;
        Tcl_DStringInit(&message);
        Tcl_DStringAppend(&message, "unsupported channel option \"", -1);
        Tcl_DStringAppend(&message, name ? name : "", -1);
        Tcl_DStringAppend(&message, "\"", 1);
        Tcl_DStringResult(ip, &message);
    }
    return TCL_ERROR;
}

static int option_error(Tcl_Interp *ip, const char *message) {
    errno = EINVAL;
    if (ip) Tcl_SetObjResult(ip, Tcl_NewStringObj(message, -1));
    return TCL_ERROR;
}

static int set_translation(Tcl_Interp *ip, Tcl_Channel c, const char *value) {
    Tcl_Size count;
    const char **words;
    if (Tcl_SplitList(ip, value, &count, &words) != TCL_OK) return TCL_ERROR;
    if (count < 1 || count > 2) {
        Tcl_Free((void *)words);
        return option_error(ip, "bad value for -translation: must be a one or two element list");
    }
    int translated[2] = {-1, -1};
    for (int i = 0; i < 2; i++) {
        if (!(c->mode & (i ? TCL_WRITABLE : TCL_READABLE))) continue;
        const char *word = words[i && count == 2];
        if (!*word) continue;
        if (!strcmp(word, "platform")) { translated[i] = TR_LF; continue; }
        for (int j = 0; translations[j]; j++)
            if (!strcmp(word, translations[j])) { translated[i] = j; break; }
        if (translated[i] < 0) {
            Tcl_Free((void *)words);
            return option_error(ip, "bad value for -translation: must be one of auto, binary, cr, lf, crlf, or platform");
        }
    }
    Tcl_Free((void *)words);
    if (translated[0] == TR_BINARY || translated[1] == TR_BINARY) {
        Tcl_FreeEncoding(c->encoding);
        c->encoding = Tcl_GetEncoding(NULL, "iso8859-1");
    }
    if (translated[0] >= 0) {
        int mode = translated[0] == TR_BINARY ? TR_LF : translated[0];
        if (c->in_translation != mode) c->skip_lf = 0;
        c->in_translation = mode;
        if (translated[0] == TR_BINARY) c->in_eofchar = c->eof = 0;
    }
    if (translated[1] >= 0)
        c->out_translation = translated[1] == TR_BINARY || translated[1] == TR_AUTO
                           ? TR_LF : translated[1];
    return TCL_OK;
}

int Tcl_SetChannelOption(Tcl_Interp *ip, Tcl_Channel c, const char *name, const char *value) {
    if (!c || !name || !value) return bad_option(ip, name);
    if (c->read_copy || c->write_copy)
        return option_error(ip, "unable to set channel options: background copy in progress");
    int index = option_index(name);
    int number;
    switch (index) {
    case OPT_BLOCKING:
        if (Tcl_GetBoolean(ip, value, &number) != TCL_OK) return TCL_ERROR;
        if (!set_blocking(c, !number)) { error_result(ip, "could not set blocking mode"); return TCL_ERROR; }
        return TCL_OK;
    case OPT_BUFFERING:
        if (*value) for (int i = 0; buffering_modes[i]; i++) {
            if (strncmp(value, buffering_modes[i], strlen(value))) continue;
            c->buffering = i;
            return TCL_OK;
        }
        return option_error(ip, "bad value for -buffering: must be one of full, line, or none");
    case OPT_BUFFERSIZE:
        if (Tcl_GetInt(ip, value, &number) != TCL_OK) return TCL_ERROR;
        Tcl_SetChannelBufferSize(c, number);
        return TCL_OK;
    case OPT_ENCODING: {
        Tcl_Encoding encoding = Tcl_GetEncoding(ip, value);
        if (!encoding) { errno = EINVAL; return TCL_ERROR; }
        Tcl_FreeEncoding(c->encoding);
        c->encoding = encoding;
        return TCL_OK;
    }
    case OPT_EOFCHAR:
        if ((*value && value[1]) || (unsigned char)*value > 127)
            return option_error(ip, "bad value for -eofchar: must be non-NUL ASCII character");
        if (c->mode & TCL_READABLE) c->in_eofchar = (unsigned char)*value;
        c->eof = c->physical_eof = c->blocked = 0;
        return TCL_OK;
    case OPT_PROFILE:
        for (int i = 0; profile_names[i]; i++) {
            if (strcmp(value, profile_names[i])) continue;
            c->profile = i;
            return TCL_OK;
        }
        return option_error(ip, "bad channel profile: must be replace, strict, or tcl8");
    case OPT_TRANSLATION:
        return set_translation(ip, c, value);
    default:
        return c->type->setOptionProc ? c->type->setOptionProc(c->data, ip, name, value)
                                     : bad_option(ip, name);
    }
}

int Tcl_GetChannelOption(Tcl_Interp *ip, Tcl_Channel c, const char *name, Tcl_DString *result) {
    if (!c || !result) return bad_option(ip, name);
    int index = option_index(name);
    int all = !name || !*name;
    if (!all && index < 0)
        return c->type->getOptionProc ? c->type->getOptionProc(c->data, ip, name, result)
                                     : bad_option(ip, name);
    char size[32], eofchar[] = {(char)c->in_eofchar, 0}, translation[16];
    snprintf(size, sizeof(size), "%d", c->buffer_size);
    if ((c->mode & (TCL_READABLE|TCL_WRITABLE)) == (TCL_READABLE|TCL_WRITABLE))
        snprintf(translation, sizeof(translation), "%s %s",
                 translations[c->in_translation], translations[c->out_translation]);
    else
        snprintf(translation, sizeof(translation), "%s",
                 translations[c->mode & TCL_READABLE ? c->in_translation : c->out_translation]);
    int nonblocking = c->read_copy || c->write_copy ? c->saved_nonblocking : c->nonblocking;
    const char *values[] = {nonblocking ? "0" : "1", buffering_modes[c->buffering],
        size, Tcl_GetEncodingName(c->encoding), eofchar, profile_names[c->profile], translation};
    if (!all) Tcl_DStringAppend(result, values[index], -1);
    else {
        for (int i = 0; i < OPT_COUNT; i++) {
            Tcl_DStringAppendElement(result, options[i]);
            Tcl_DStringAppendElement(result, values[i]);
        }
        if (c->type->getOptionProc) return c->type->getOptionProc(c->data, ip, NULL, result);
    }
    return TCL_OK;
}

#include "ir/channel.h"

struct ChannelCopy {
    Tcl_Interp *interp;
    Tcl_Channel input, output;
    Tcl_Obj *callback;
    Tcl_TimerToken timer;
    Tcl_WideInt limit, total;
    int input_done, error, writing_error, drain_on_cancel;
    Tcl_Channel waiting_channel;
    Xtl_ChannelMachine machine;
};

static int synchronous_copy(Tcl_Channel c) {
    return (c->read_copy && !c->read_copy->callback) ||
           (c->write_copy && !c->write_copy->callback);
}

static void copy_interp_deleted(void *data, Tcl_Interp *interp);
static void copy_ready(void *data, int mask);

static void restore_copy_channel(Tcl_Channel c) {
    if (!c->read_copy && !c->write_copy) set_blocking(c, c->saved_nonblocking);
}

static void stop_copy(ChannelCopy *copy, int cancelled) {
    Tcl_Channel in = copy->input, out = copy->output;
    if (copy->timer) Tcl_DeleteTimerHandler(copy->timer);
    if (copy->waiting_channel)
        Tcl_DeleteChannelHandler(copy->waiting_channel, copy_ready, copy);
    if (copy->callback) Tcl_DontCallWhenDeleted(copy->interp, copy_interp_deleted, copy);
    in->read_copy = NULL;
    out->write_copy = NULL;
    if (cancelled && copy->drain_on_cancel && !out->closing && buffered(&out->output)) {
        if (out->nonblocking && !out->flush_timer)
            out->flush_timer = Tcl_CreateTimerHandler(0, drain_output, out);
    }
    restore_copy_channel(in);
    if (in != out) restore_copy_channel(out);
    if (copy->callback) Tcl_DecrRefCount(copy->callback);
    free(copy);
}

static void copy_interp_deleted(void *data, Tcl_Interp *interp) {
    (void)interp;
    stop_copy(data, 1);
}

static void cancel_copies(Tcl_Channel c, Tcl_Interp *ip, int directions) {
    if ((directions & TCL_READABLE) && c->read_copy && (!ip || c->read_copy->interp == ip))
        stop_copy(c->read_copy, 1);
    if ((directions & TCL_WRITABLE) && c->write_copy && (!ip || c->write_copy->interp == ip))
        stop_copy(c->write_copy, 1);
}

static void copy_error(ChannelCopy *copy, int writing, int err) {
    copy->error = err;
    copy->writing_error = writing;
}

static int copy_complete(void *data) {
    ChannelCopy *copy = data;
    return !copy->limit || copy->input_done || copy->limit == copy->total;
}

static int copy_drain(void *data) {
    ChannelCopy *copy = data;
    Tcl_Channel out = copy->output;
    if (buffered(&out->output) || out->flush_error) {
        int status = flush_channel(out);
        if (status < 0) copy_error(copy, 1, errno);
        return status;
    }
    return 1;
}

/* One bounded transfer; the lowered machine drains before reading again. */
static int copy_transfer(void *data) {
    ChannelCopy *copy = data;
    Tcl_Channel in = copy->input, out = copy->output;
    copy->drain_on_cancel = 1;
    if (!begin_read(in)) { copy_error(copy, 0, errno); return -1; }

    char bytes[4096];
    Tcl_Size length = 0, count = 0, limit = sizeof(bytes) / 4;
    if (copy->limit >= 0 && copy->limit - copy->total < limit)
        limit = (Tcl_Size)(copy->limit - copy->total);
    int move_bytes = !in->in_eofchar && in->in_translation == TR_LF &&
        out->out_translation == TR_LF && (in->encoding == out->encoding) &&
        (byte_encoding(in) || (copy->limit < 0 && in->profile == 1 && out->profile == 1));
    int status = 1;
    if (move_bytes) {
        limit = sizeof(bytes);
        if (copy->limit >= 0 && copy->limit - copy->total < limit)
            limit = (Tcl_Size)(copy->limit - copy->total);
        while (count < limit) {
            status = fill_input(in, 0);
            if (status <= 0) break;
            size_t step = buffered(&in->input);
            if (step > (size_t)(limit - count)) step = (size_t)(limit - count);
            memcpy(bytes + count, in->input.bytes + in->input.start, step);
            consume(&in->input, step);
            count += (Tcl_Size)step;
        }
        in->eof = status == 0;
        length = count;
    } else {
        InputCursor cursor = {0, in->skip_lf};
        while (count < limit) {
            char unit[8];
            status = translated_unit(in, &cursor, 1, unit);
            if (status <= 0) break;
            memcpy(bytes + length, unit, (size_t)status);
            length += status;
            count++;
        }
        commit_read(in, &cursor, status);
    }
    if (status < 0 && !in->blocked) copy_error(copy, 0, errno);
    copy->input_done = status == 0 || copy->error;
    if (count) {
        if (count > LLONG_MAX - copy->total) { copy_error(copy, 0, EOVERFLOW); return -1; }
        if (write_data(out, bytes, length, !move_bytes, 0) < 0) {
            copy_error(copy, 1, errno);
            copy->input_done = 1;
        } else {
            copy->total += count;
        }
    }
    return 0;
}

static int copy_step(ChannelCopy *copy) {
    static const Xtl_ChannelActions actions = {
        copy_complete, copy_drain, copy_transfer
    };
    return Xtl_ChannelResume(&copy->machine, &actions, copy);
}
static void copy_message(ChannelCopy *copy, Tcl_DString *message) {
    Tcl_Channel channel = copy->writing_error ? copy->output : copy->input;
    Tcl_DStringAppend(message, copy->writing_error ? "error writing \"" : "error reading \"", -1);
    Tcl_DStringAppend(message, channel->name ? channel->name : "", -1);
    Tcl_DStringAppend(message, "\": ", -1);
    Tcl_DStringAppend(message, strerror(copy->error), -1);
}

static void copy_event(void *data) {
    ChannelCopy *copy = data;
    copy->timer = NULL;
    Tcl_Interp *ip = copy->interp;
    if (Tcl_InterpDeleted(ip)) { stop_copy(copy, 1); return; }
    if (!copy_step(copy)) {
        Tcl_Channel wait = NULL;
        int mask = 0;
        if (buffered(&copy->output->output)) {
            wait = copy->output;
            mask = TCL_WRITABLE;
        } else if (copy->input->blocked) {
            wait = copy->input;
            mask = TCL_READABLE;
        }
        if (wait && (fd_driver(wait->type) || wait->type->watchProc)) {
            copy->waiting_channel = wait;
            Tcl_CreateChannelHandler(wait, mask, copy_ready, copy);
        } else {
            /* Drivers without watchProc cannot signal readiness. */
            copy->timer = Tcl_CreateTimerHandler(wait ? 1 : 0, copy_event, copy);
        }
        return;
    }
    Tcl_Obj *callback = Tcl_DuplicateObj(copy->callback);
    Tcl_IncrRefCount(callback);
    Tcl_Obj *count = Tcl_NewWideIntObj(copy->total);
    Tcl_IncrRefCount(count);
    Tcl_Obj *message = NULL;
    if (copy->error) {
        Tcl_DString text;
        Tcl_DStringInit(&text);
        copy_message(copy, &text);
        message = Tcl_NewStringObj(Tcl_DStringValue(&text), Tcl_DStringLength(&text));
        Tcl_IncrRefCount(message);
        Tcl_DStringFree(&text);
    }
    Tcl_Preserve(ip);
    stop_copy(copy, 0);
    Tcl_InterpState saved = Tcl_SaveInterpState(ip, TCL_OK);
    int status = Tcl_ListObjAppendElement(ip, callback, count);
    if (status == TCL_OK && message) status = Tcl_ListObjAppendElement(ip, callback, message);
    if (status == TCL_OK) status = Tcl_EvalObjEx(ip, callback, TCL_EVAL_GLOBAL | TCL_EVAL_NOERR);
    if (status != TCL_OK && !Tcl_InterpDeleted(ip)) {
        /* Queue an idle invocation through the existing script event loop. */
        Tcl_Obj *words[] = {Tcl_NewStringObj("::error", -1), Tcl_GetObjResult(ip)};
        Tcl_IncrRefCount(words[0]);
        Tcl_IncrRefCount(words[1]);
        Tcl_Obj *report = Tcl_NewListObj(2, words);
        Tcl_IncrRefCount(report);
        Tcl_Obj *later[] = {Tcl_NewStringObj("::after", -1), Tcl_NewStringObj("idle", -1), report};
        Tcl_IncrRefCount(later[0]);
        Tcl_IncrRefCount(later[1]);
        Tcl_EvalObjv(ip, 3, later, TCL_EVAL_GLOBAL | TCL_EVAL_NOERR);
        Tcl_DecrRefCount(later[1]);
        Tcl_DecrRefCount(later[0]);
        Tcl_DecrRefCount(report);
        Tcl_DecrRefCount(words[1]);
        Tcl_DecrRefCount(words[0]);
    }
    if (saved) Tcl_RestoreInterpState(ip, saved);
    if (message) Tcl_DecrRefCount(message);
    Tcl_DecrRefCount(count);
    Tcl_DecrRefCount(callback);
    Tcl_Release(ip);
}

static void copy_ready(void *data, int mask) {
    (void)mask;
    ChannelCopy *copy = data;
    Tcl_Channel wait = copy->waiting_channel;
    copy->waiting_channel = NULL;
    Tcl_DeleteChannelHandler(wait, copy_ready, copy);
    copy_event(copy);
}

int Xtl_ChannelCopy(Tcl_Interp *ip, Tcl_Channel in, Tcl_Channel out,
                    Tcl_WideInt limit, Tcl_Obj *callback) {
    if (!check_io(in, TCL_READABLE) || !check_io(out, TCL_WRITABLE)) {
        error_result(ip, "cannot copy channel"); return TCL_ERROR;
    }
    /* A custom driver must actually support nonblocking I/O: otherwise a
     * background transfer could block the event loop inside the driver. */
    if (callback && (!in->type->blockModeProc || !out->type->blockModeProc))
        return option_error(ip, "background channel copy requires nonblocking channels");
    if (!callback && (in->write_copy || out->read_copy))
        return option_error(ip, "cannot start a blocking copy during a background copy on the same channel");
    ChannelCopy *copy = calloc(1, sizeof(*copy));
    if (!copy) { error_result(ip, "cannot copy channel"); return TCL_ERROR; }
    if (!in->write_copy) in->saved_nonblocking = in->nonblocking;
    if (!out->read_copy) out->saved_nonblocking = out->nonblocking;
    if (!set_blocking(in, callback != NULL) || !set_blocking(out, callback != NULL)) {
        int err = errno;
        restore_copy_channel(in);
        restore_copy_channel(out);
        free(copy);
        errno = err;
        error_result(ip, "cannot change channel blocking mode");
        return TCL_ERROR;
    }
    *copy = (ChannelCopy){.interp = ip, .input = in, .output = out, .callback = callback,
                          .limit = limit < 0 ? -1 : limit};
    if (!Xtl_ChannelLower(&copy->machine, Xtl_ChannelCopyProgram())) {
        restore_copy_channel(in);
        restore_copy_channel(out);
        free(copy);
        return option_error(ip, "invalid channel copy program");
    }
    if (copy->limit && out->flush_timer) {
        copy->drain_on_cancel = 1;
        cancel_drain(out);
    }
    in->read_copy = out->write_copy = copy;
    if (callback) {
        Tcl_IncrRefCount(callback);
        Tcl_CallWhenDeleted(ip, copy_interp_deleted, copy);
        copy->timer = Tcl_CreateTimerHandler(0, copy_event, copy);
        Tcl_ResetResult(ip);
        return TCL_OK;
    }
    while (!copy_step(copy)) {}
    int status = TCL_OK;
    if (copy->error) {
        Tcl_DString text;
        Tcl_DStringInit(&text);
        copy_message(copy, &text);
        errno = copy->error;
        Tcl_PosixError(ip);
        Tcl_DStringResult(ip, &text);
        status = TCL_ERROR;
    } else {
        Tcl_SetObjResult(ip, Tcl_NewWideIntObj(copy->total));
    }
    stop_copy(copy, 0);
    return status;
}
