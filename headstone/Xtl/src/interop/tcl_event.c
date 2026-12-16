#include "event_internal.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <poll.h>
#endif

#ifndef _WIN32
struct FileHandler {
    struct FileHandler *next;
    Tcl_FileProc *proc;
    void *data;
    void *owner;
    int fd;
    int mask;
    int active;
    unsigned long generation;
};
#endif

struct TimerCall {
    struct TimerCall *next;
    Tcl_TimerProc *proc;
    void *data;
    long long due;
    uintptr_t id;
};

struct IdleCall {
    struct IdleCall *next;
    Tcl_IdleProc *proc;
    void *data;
    uintptr_t id;
};

struct ActiveEvent {
    struct ActiveEvent *previous;
    Tcl_Event *event;
};

static _Thread_local struct {
    Tcl_Event *head;
    Tcl_Event *tail;
    Tcl_Event *mark;
    struct ActiveEvent *active;
    struct TimerCall *timers;
    struct IdleCall *idle;
    struct IdleCall *idle_tail;
    uintptr_t timer_id;
    uintptr_t idle_id;
#ifndef _WIN32
    struct FileHandler *files;
    unsigned long file_generation;
#endif
} event_loop;

#ifndef _WIN32
void Xtl_SetFileWatch(int fd, void *owner, int mask, Tcl_FileProc *proc, void *clientData) {
    struct FileHandler **slot = &event_loop.files;
    while (*slot && ((*slot)->fd != fd || (*slot)->owner != owner)) slot = &(*slot)->next;
    if (!*slot) {
        *slot = Tcl_Alloc(sizeof(**slot));
        **slot = (struct FileHandler){.fd = fd, .owner = owner};
    }
    (*slot)->proc = proc;
    (*slot)->data = clientData;
    (*slot)->mask = mask & (TCL_READABLE | TCL_WRITABLE | TCL_EXCEPTION);
    (*slot)->generation = ++event_loop.file_generation;
    (*slot)->active = 0;
}

void Xtl_ClearFileWatch(int fd, void *owner) {
    struct FileHandler **slot = &event_loop.files;
    while (*slot && ((*slot)->fd != fd || (*slot)->owner != owner)) slot = &(*slot)->next;
    if (*slot) {
        struct FileHandler *old = *slot;
        *slot = old->next;
        Tcl_Free(old);
    }
}

void Tcl_CreateFileHandler(int fd, int mask, Tcl_FileProc *proc, void *clientData) {
    Xtl_SetFileWatch(fd, NULL, mask, proc, clientData);
}

void Tcl_DeleteFileHandler(int fd) {
    Xtl_ClearFileWatch(fd, NULL);
}

/* Poll takes an independent snapshot: callbacks can replace or delete any
 * registration and can recursively dispatch events. No handler pointer is
 * retained after invoking user code. */
static int service_files(int timeout) {
    size_t count = 0;
    for (struct FileHandler *file = event_loop.files; file; file = file->next)
        if (file->mask && file->proc && !file->active) ++count;
    if (!count) return -1;
    if (count > SIZE_MAX / sizeof(struct pollfd) || count > SIZE_MAX / sizeof(void *)) return 0;
    struct pollfd *fds = Tcl_AttemptAlloc(count * sizeof(*fds));
    if (!fds) return 0;
    void **owners = Tcl_AttemptAlloc(count * sizeof(*owners));
    if (!owners) { Tcl_Free(fds); return 0; }
    size_t i = 0;
    for (struct FileHandler *file = event_loop.files; file; file = file->next) {
        if (!file->mask || !file->proc || file->active) continue;
        short mask = 0;
        if (file->mask & TCL_READABLE) mask |= POLLIN;
        if (file->mask & TCL_WRITABLE) mask |= POLLOUT;
        if (file->mask & TCL_EXCEPTION) mask |= POLLPRI;
        owners[i] = file->owner;
        fds[i++] = (struct pollfd){.fd = file->fd, .events = mask};
    }
    int ready;
    do { ready = poll(fds, count, timeout); } while (ready < 0 && errno == EINTR);
    int dispatched = 0;
    for (i = 0; ready > 0 && i < count; ++i) {
        if (!fds[i].revents) continue;
        struct FileHandler *file = event_loop.files;
        while (file && (file->fd != fds[i].fd || file->owner != owners[i])) file = file->next;
        if (!file || file->active || !file->proc) continue;
        int mask = 0;
        if (fds[i].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) mask |= TCL_READABLE;
        if (fds[i].revents & (POLLOUT | POLLERR | POLLNVAL)) mask |= TCL_WRITABLE;
        if (fds[i].revents & POLLPRI) mask |= TCL_EXCEPTION;
        mask &= file->mask;
        if (!mask) continue;
        int fd = file->fd;
        void *owner = file->owner;
        Tcl_FileProc *proc = file->proc;
        void *data = file->data;
        unsigned long generation = file->generation;
        file->active = 1;
        proc(data, mask);
        struct FileHandler **slot = &event_loop.files;
        while (*slot && ((*slot)->fd != fd || (*slot)->owner != owner))
            slot = &(*slot)->next;
        file = *slot;
        if (file && file->generation == generation) {
            file->active = 0;
            /* Round-robin ready descriptors, including distinct subscribers
             * for one fd, so a persistent watch cannot starve the others. */
            if (file->next) {
                *slot = file->next;
                struct FileHandler **tail = &event_loop.files;
                while (*tail) tail = &(*tail)->next;
                file->next = NULL;
                *tail = file;
            }
        }
        dispatched = 1;
        break;
    }
    Tcl_Free(fds);
    Tcl_Free(owners);
    return dispatched;
}
#endif

void Tcl_GetTime(Tcl_Time *timePtr) {
    struct timespec now;
    if (timespec_get(&now, TIME_UTC) != TIME_UTC)
        Tcl_Panic("unable to read the wall clock");
    timePtr->sec = (long long)now.tv_sec;
    timePtr->usec = now.tv_nsec / 1000;
}

long long Tcl_GetMonotonicTime(void) {
#ifdef _WIN32
    LARGE_INTEGER ticks, frequency;
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&ticks))
        Tcl_Panic("unable to read the monotonic clock");
    long long seconds = ticks.QuadPart / frequency.QuadPart;
    long long tail = ticks.QuadPart % frequency.QuadPart;
    return seconds * 1000000 + (long long)((long double)tail * 1000000 / frequency.QuadPart);
#else
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        Tcl_Panic("unable to read the monotonic clock");
    return (long long)now.tv_sec * 1000000 + now.tv_nsec / 1000;
#endif
}

void Tcl_SleepMicroSeconds(long long microseconds) {
    while (microseconds > 0) {
        /* Bound each wait to fit both a 32-bit time_t and Windows Sleep. */
        const long long day = 86400LL * 1000000;
        long long duration = microseconds < day ? microseconds : day;
#ifdef _WIN32
        Sleep((DWORD)((duration + 999) / 1000));
#else
        struct timespec remaining = {
            (time_t)(duration / 1000000),
            (long)(duration % 1000000) * 1000
        };
        while (nanosleep(&remaining, &remaining) < 0 && errno == EINTR) {}
#endif
        microseconds -= duration;
    }
}

void Tcl_Sleep(int milliseconds) {
    Tcl_SleepMicroSeconds((long long)milliseconds * 1000);
}

Tcl_TimerToken Tcl_CreateTimerHandlerMicroSeconds(long long microseconds,
                                                  Tcl_TimerProc *proc, void *clientData) {
    long long now = Tcl_GetMonotonicTime();
    if (microseconds < 0) microseconds = 0;
    if (microseconds > LLONG_MAX - now) return NULL;
    if (++event_loop.timer_id == 0) Tcl_Panic("timer token space exhausted");
    struct TimerCall *timer = Tcl_Alloc(sizeof(*timer));
    timer->due = now + microseconds;
    timer->id = event_loop.timer_id;
    timer->proc = proc;
    timer->data = clientData;

    struct TimerCall **slot = &event_loop.timers;
    while (*slot && (*slot)->due <= timer->due) slot = &(*slot)->next;
    timer->next = *slot;
    *slot = timer;
    return (Tcl_TimerToken)timer->id;
}

Tcl_TimerToken Tcl_CreateTimerHandler(int milliseconds, Tcl_TimerProc *proc,
                                      void *clientData) {
    return Tcl_CreateTimerHandlerMicroSeconds((long long)milliseconds * 1000, proc, clientData);
}

void Tcl_DeleteTimerHandler(Tcl_TimerToken token) {
    struct TimerCall **slot = &event_loop.timers;
    while (*slot && (*slot)->id != (uintptr_t)token) slot = &(*slot)->next;
    if (*slot) {
        struct TimerCall *timer = *slot;
        *slot = timer->next;
        Tcl_Free(timer);
    }
}

static int service_timers(long long now) {
    uintptr_t last_id = event_loop.timer_id;
    int handled = 0;
    for (;;) {
        struct TimerCall **slot = &event_loop.timers;
        while (*slot && (*slot)->due <= now && (*slot)->id > last_id)
            slot = &(*slot)->next;
        struct TimerCall *timer = *slot;
        if (!timer || timer->due > now) return handled;
        *slot = timer->next;
        Tcl_TimerProc *proc = timer->proc;
        void *data = timer->data;
        Tcl_Free(timer);
        handled = 1;
        proc(data);
    }
}

void Tcl_DoWhenIdle(Tcl_IdleProc *proc, void *clientData) {
    if (++event_loop.idle_id == 0) Tcl_Panic("idle callback sequence exhausted");
    struct IdleCall *call = Tcl_Alloc(sizeof(*call));
    *call = (struct IdleCall){NULL, proc, clientData, event_loop.idle_id};
    if (event_loop.idle_tail) {
        event_loop.idle_tail->next = call;
    } else {
        event_loop.idle = call;
    }
    event_loop.idle_tail = call;
}

void Tcl_CancelIdleCall(Tcl_IdleProc *proc, void *clientData) {
    struct IdleCall **slot = &event_loop.idle;
    struct IdleCall *prev = NULL;
    while (*slot) {
        struct IdleCall *call = *slot;
        if (call->proc == proc && call->data == clientData) {
            if (event_loop.idle_tail == call) event_loop.idle_tail = prev;
            *slot = call->next;
            Tcl_Free(call);
        } else {
            prev = call;
            slot = &call->next;
        }
    }
}

static int service_idle(void) {
    int handled = 0;
    uintptr_t last_id = event_loop.idle_id;
    while (event_loop.idle && event_loop.idle->id <= last_id) {
        struct IdleCall *call = event_loop.idle;
        event_loop.idle = call->next;
        if (!event_loop.idle) event_loop.idle_tail = NULL;
        Tcl_IdleProc *proc = call->proc;
        void *data = call->data;
        Tcl_Free(call);
        handled = 1;
        proc(data);
    }
    return handled;
}

void Tcl_QueueEvent(Tcl_Event *evPtr, int position) {
    /* A queue local to the calling thread needs no alert to wake that thread. */
    position &= ~TCL_QUEUE_ALERT_IF_EMPTY;
    switch (position) {
    case TCL_QUEUE_TAIL:
        evPtr->nextPtr = NULL;
        if (event_loop.tail) {
            event_loop.tail->nextPtr = evPtr;
        } else {
            event_loop.head = evPtr;
        }
        event_loop.tail = evPtr;
        break;
    case TCL_QUEUE_MARK: {
        Tcl_Event **slot = event_loop.mark ? &event_loop.mark->nextPtr : &event_loop.head;
        evPtr->nextPtr = *slot;
        *slot = evPtr;
        event_loop.mark = evPtr;
        if (!evPtr->nextPtr) event_loop.tail = evPtr;
        break;
    }
    case TCL_QUEUE_HEAD:
        evPtr->nextPtr = event_loop.head;
        event_loop.head = evPtr;
        if (!event_loop.tail) event_loop.tail = evPtr;
        break;
    default:
        Tcl_Panic("invalid event queue position %d", position);
    }
}

static int event_is_active(Tcl_Event *event) {
    for (struct ActiveEvent *active = event_loop.active; active; active = active->previous) {
        if (active->event == event) return 1;
    }
    return 0;
}

static void delete_event(Tcl_Event *event) {
    Tcl_Event **slot = &event_loop.head;
    Tcl_Event *prev = NULL;
    while (*slot != event) {
        prev = *slot;
        slot = &prev->nextPtr;
    }
    *slot = event->nextPtr;
    if (event_loop.tail == event) event_loop.tail = prev;
    if (event_loop.mark == event) event_loop.mark = prev;
    Tcl_Free(event);
}

void Tcl_DeleteEvents(Tcl_EventDeleteProc *proc, void *clientData) {
    Tcl_Event *event = event_loop.head;
    while (event) {
        if (event_is_active(event)) {
            event = event->nextPtr;
            continue;
        }
        struct ActiveEvent active = {event_loop.active, event};
        event_loop.active = &active;
        int remove = proc(event, clientData);
        event_loop.active = active.previous;
        Tcl_Event *next = event->nextPtr;
        if (remove) delete_event(event);
        event = next;
    }
}

int Tcl_ServiceEvent(int flags) {
    if (!(flags & TCL_ALL_EVENTS)) flags |= TCL_ALL_EVENTS;
    for (Tcl_Event *event = event_loop.head; event; event = event->nextPtr) {
        if (!event->proc || event_is_active(event)) continue;
        struct ActiveEvent active = {event_loop.active, event};
        event_loop.active = &active;
        int handled = event->proc(event, flags);
        event_loop.active = active.previous;
        if (handled) {
            delete_event(event);
            return 1;
        }
    }
    return 0;
}

int Tcl_DoOneEvent(int flags) {
    if (!(flags & TCL_ALL_EVENTS)) flags |= TCL_ALL_EVENTS;
    if ((flags & TCL_ALL_EVENTS) == TCL_IDLE_EVENTS) return service_idle();

    if (Tcl_ServiceEvent(flags)) return 1;
    if ((flags & TCL_TIMER_EVENTS) && event_loop.timers &&
        service_timers(Tcl_GetMonotonicTime())) return 1;
#ifndef _WIN32
    if ((flags & TCL_FILE_EVENTS) && service_files(0) == 1) return 1;
#endif
    if ((flags & TCL_IDLE_EVENTS) && service_idle()) return 1;
#ifndef _WIN32
    if ((flags & TCL_FILE_EVENTS) && !(flags & TCL_DONT_WAIT) && event_loop.files) {
        int timeout = -1;
        if ((flags & TCL_TIMER_EVENTS) && event_loop.timers) {
            long long remaining = event_loop.timers->due - Tcl_GetMonotonicTime();
            if (remaining <= 0) timeout = 0;
            else if (remaining / 1000 >= INT_MAX) timeout = INT_MAX;
            else timeout = (int)((remaining + 999) / 1000);
        }
        int fileStatus = service_files(timeout);
        if (fileStatus == 1) return 1;
        if (fileStatus == 0) {
            if ((flags & TCL_TIMER_EVENTS) && event_loop.timers)
                return service_timers(Tcl_GetMonotonicTime());
            return 0;
        }
    }
#endif
    if ((flags & TCL_DONT_WAIT) || !(flags & TCL_TIMER_EVENTS) || !event_loop.timers)
        return 0;

    long long now;
    while ((now = Tcl_GetMonotonicTime()) < event_loop.timers->due)
        Tcl_SleepMicroSeconds(event_loop.timers->due - now);
    return service_timers(now);
}
