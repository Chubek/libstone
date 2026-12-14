#include "xtl_tcl_async.h"

#include <stdatomic.h>

/* Signal handlers may only use lock-free atomic operations. */
#if ATOMIC_INT_LOCK_FREE != 2
#error "Tcl async handlers require always-lock-free atomic int operations"
#endif

struct Tcl_AsyncHandler_ {
    struct Tcl_AsyncHandler_ *next;
    Tcl_AsyncProc *proc;
    void *data;
    atomic_int ready;
};

static _Thread_local struct {
    Tcl_AsyncHandler first;
    Tcl_AsyncHandler last;
    int active;
} handlers;

Tcl_AsyncHandler Tcl_AsyncCreate(Tcl_AsyncProc *proc, void *clientData) {
    Tcl_AsyncHandler handler = Tcl_Alloc(sizeof(*handler));
    handler->next = NULL;
    handler->proc = proc;
    handler->data = clientData;
    atomic_init(&handler->ready, 0);
    if (handlers.last) handlers.last->next = handler;
    else handlers.first = handler;
    handlers.last = handler;
    return handler;
}

void Tcl_AsyncMark(Tcl_AsyncHandler handler) {
    atomic_store_explicit(&handler->ready, 1, memory_order_release);
}

int Tcl_AsyncMarkFromSignal(Tcl_AsyncHandler handler, int sigNumber) {
    (void)sigNumber;
    Tcl_AsyncMark(handler);
    return 1;
}

int Tcl_AsyncReady(void) {
    if (handlers.active) return 0;
    for (Tcl_AsyncHandler p = handlers.first; p; p = p->next)
        if (atomic_load_explicit(&p->ready, memory_order_acquire)) return 1;
    return 0;
}

int Tcl_AsyncInvoke(Tcl_Interp *interp, int code) {
    if (handlers.active || !Tcl_AsyncReady()) return code;
    if (!interp) code = 0;
    handlers.active = 1;
    for (;;) {
        Tcl_AsyncHandler p;
        for (p = handlers.first; p; p = p->next)
            if (atomic_exchange_explicit(&p->ready, 0, memory_order_acq_rel))
                break;
        if (!p) break;
        /* A callback may delete any handler, including itself. */
        Tcl_AsyncProc *proc = p->proc;
        void *data = p->data;
        code = proc(data, interp, code);
    }
    handlers.active = 0;
    return code;
}

void Tcl_AsyncDelete(Tcl_AsyncHandler handler) {
    Tcl_AsyncHandler *slot = &handlers.first;
    Tcl_AsyncHandler previous = NULL;
    while (*slot && *slot != handler) {
        previous = *slot;
        slot = &(*slot)->next;
    }
    if (!*slot) Tcl_Panic("Tcl_AsyncDelete: handler not owned by current thread");
    *slot = handler->next;
    if (handlers.last == handler) handlers.last = previous;
    Tcl_Free(handler);
}
