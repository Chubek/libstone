#define _POSIX_C_SOURCE 200809L
#include "xtl_tcl_thread.h"

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

/* All opaque handle initialization and join-list operations share this lock.
 * Finalization, as in Tcl, requires that nobody is using the object. */
static pthread_mutex_t initLock = PTHREAD_MUTEX_INITIALIZER;
struct Tcl_Mutex_ { pthread_mutex_t mutex; unsigned depth; };
struct Tcl_Condition_ { pthread_cond_t cond; };
struct Tcl_ThreadDataKey_ { int unused; };
typedef struct Data {
    Tcl_ThreadDataKey key;
    void *value;
    struct Data *next;
} Data;
typedef struct Handler {
    Tcl_ExitProc *proc;
    void *data;
    struct Handler *next;
} Handler;
typedef struct ThreadState { Data *data; Handler *handlers; } ThreadState;
typedef struct Joinable { pthread_t id; struct Joinable *next; } Joinable;
static Joinable *joinables;
static pthread_key_t stateKey;
static pthread_once_t stateOnce = PTHREAD_ONCE_INIT;

static void fail(void) { abort(); }
static void *allocate(size_t size) {
    void *p = calloc(1, size ? size : 1);
    if (!p) fail();
    return p;
}
static void freeState(void *ptr) {
    ThreadState *s = ptr;
    Data *d;
    Handler *h;
    if (!s) return;
    while ((d = s->data)) { s->data = d->next; free(d->value); free(d); }
    while ((h = s->handlers)) { s->handlers = h->next; free(h); }
    free(s);
}
static void initState(void) {
    if (pthread_key_create(&stateKey, freeState)) fail();
}
static ThreadState *state(int create) {
    ThreadState *s;
    pthread_once(&stateOnce, initState);
    s = pthread_getspecific(stateKey);
    if (!s && create) {
        s = allocate(sizeof(*s));
        if (pthread_setspecific(stateKey, s)) fail();
    }
    return s;
}
static struct Tcl_Mutex_ *getMutex(Tcl_Mutex *ptr) {
    struct Tcl_Mutex_ *m;
    pthread_mutex_lock(&initLock);
    m = *ptr;
    if (!m) {
        pthread_mutexattr_t attr;
        m = allocate(sizeof(*m));
        if (pthread_mutexattr_init(&attr)) fail();
        if (pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE)) fail();
        if (pthread_mutex_init(&m->mutex, &attr)) fail();
        pthread_mutexattr_destroy(&attr);
        *ptr = m;
    }
    pthread_mutex_unlock(&initLock);
    return m;
}
static struct Tcl_Condition_ *getCondition(Tcl_Condition *ptr) {
    struct Tcl_Condition_ *c;
    pthread_mutex_lock(&initLock);
    c = *ptr;
    if (!c) {
        c = allocate(sizeof(*c));
        if (pthread_cond_init(&c->cond, NULL)) fail();
        *ptr = c;
    }
    pthread_mutex_unlock(&initLock);
    return c;
}
void Tcl_MutexLock(Tcl_Mutex *p) {
    struct Tcl_Mutex_ *m = getMutex(p);
    if (pthread_mutex_lock(&m->mutex)) fail();
    ++m->depth;
}
void Tcl_MutexUnlock(Tcl_Mutex *p) {
    struct Tcl_Mutex_ *m = getMutex(p);
    --m->depth;
    if (pthread_mutex_unlock(&m->mutex)) fail();
}
void Tcl_MutexFinalize(Tcl_Mutex *p) {
    pthread_mutex_lock(&initLock);
    if (*p) {
        if (pthread_mutex_destroy(&(*p)->mutex)) fail();
        free(*p); *p = NULL;
    }
    pthread_mutex_unlock(&initLock);
}
void Tcl_ConditionNotify(Tcl_Condition *p) {
    if (pthread_cond_broadcast(&getCondition(p)->cond)) fail();
}
void Tcl_ConditionWait(Tcl_Condition *p, Tcl_Mutex *m, const Tcl_Time *t) {
    struct Tcl_Condition_ *c = getCondition(p);
    struct Tcl_Mutex_ *mutex = getMutex(m);
    unsigned depth = mutex->depth;
    if (!depth) fail();
    while (mutex->depth > 1) {
        --mutex->depth;
        if (pthread_mutex_unlock(&mutex->mutex)) fail();
    }
    mutex->depth = 0;
    if (!t) {
        pthread_cond_wait(&c->cond, &mutex->mutex);
    } else {
        struct timespec deadline;
        long long usec;
        clock_gettime(CLOCK_REALTIME, &deadline);
        usec = (long long)deadline.tv_nsec / 1000 + t->usec;
        deadline.tv_sec += t->sec + usec / 1000000;
        deadline.tv_nsec = (long)(usec % 1000000) * 1000;
        if (deadline.tv_nsec < 0) { deadline.tv_nsec += 1000000000; --deadline.tv_sec; }
        pthread_cond_timedwait(&c->cond, &mutex->mutex, &deadline);
    }
    mutex->depth = 1;
    while (mutex->depth < depth) {
        if (pthread_mutex_lock(&mutex->mutex)) fail();
        ++mutex->depth;
    }
}
void Tcl_ConditionWait2(Tcl_Condition *p, Tcl_Mutex *m, long long time) {
    Tcl_Time t;
    if (time < 0) { Tcl_ConditionWait(p, m, NULL); return; }
    t.sec = time / 1000000;
    t.usec = time % 1000000;
    Tcl_ConditionWait(p, m, &t);
}
void Tcl_ConditionFinalize(Tcl_Condition *p) {
    pthread_mutex_lock(&initLock);
    if (*p) {
        if (pthread_cond_destroy(&(*p)->cond)) fail();
        free(*p); *p = NULL;
    }
    pthread_mutex_unlock(&initLock);
}
void *Tcl_GetThreadData(Tcl_ThreadDataKey *key, Tcl_Size size) {
    ThreadState *s;
    Data *d;
    Tcl_ThreadDataKey k;
    if (!key || size < 0) return NULL;
    pthread_mutex_lock(&initLock);
    if (!*key) *key = allocate(sizeof(**key));
    k = *key;
    pthread_mutex_unlock(&initLock);
    s = state(1);
    for (d = s->data; d; d = d->next) if (d->key == k) return d->value;
    d = allocate(sizeof(*d));
    d->key = k;
    d->value = allocate((size_t)size);
    d->next = s->data;
    s->data = d;
    return d->value;
}
void Tcl_CreateThreadExitHandler(Tcl_ExitProc *proc, void *data) {
    ThreadState *s = state(1);
    Handler *h = allocate(sizeof(*h));
    h->proc = proc; h->data = data; h->next = s->handlers; s->handlers = h;
}
void Tcl_DeleteThreadExitHandler(Tcl_ExitProc *proc, void *data) {
    ThreadState *s = state(0);
    Handler **p, *h;
    if (!s) return;
    for (p = &s->handlers; (h = *p); p = &h->next) {
        if (h->proc == proc && h->data == data) { *p = h->next; free(h); return; }
    }
}
void Tcl_FinalizeThread(void) {
    ThreadState *s = state(0);
    Handler *h;
    if (!s) return;
    while ((h = s->handlers)) {
        Tcl_ExitProc *proc = h->proc;
        void *data = h->data;
        s->handlers = h->next; free(h);
        proc(data);
    }
    pthread_setspecific(stateKey, NULL);
    freeState(s);
}
void Tcl_ExitThread(int status) {
    Tcl_FinalizeThread();
    pthread_exit((void *)(intptr_t)status);
}
typedef struct Start { Tcl_ThreadCreateProc *proc; void *data; } Start;
static void *startThread(void *arg) {
    Start *s = arg;
    Tcl_ThreadCreateProc *proc = s->proc;
    void *data = s->data;
    free(s);
    proc(data);
    return NULL;
}
Tcl_ThreadId Tcl_GetCurrentThread(void) { return (Tcl_ThreadId)(uintptr_t)pthread_self(); }
int Tcl_CreateThread(Tcl_ThreadId *id, Tcl_ThreadCreateProc *proc, void *data,
                     size_t stackSize, int flags) {
    pthread_attr_t attr;
    pthread_t thread;
    Start *s;
    Joinable *j = NULL;
    int rc;
    if (!id || !proc) return TCL_ERROR;
    s = allocate(sizeof(*s)); s->proc = proc; s->data = data;
    if (flags & TCL_THREAD_JOINABLE) j = allocate(sizeof(*j));
    if (pthread_attr_init(&attr)) { free(s); free(j); return TCL_ERROR; }
    if (stackSize) (void)pthread_attr_setstacksize(&attr, stackSize);
    if (!(flags & TCL_THREAD_JOINABLE) &&
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED)) {
        pthread_attr_destroy(&attr); free(s); return TCL_ERROR;
    }
    rc = pthread_create(&thread, &attr, startThread, s);
    pthread_attr_destroy(&attr);
    if (rc) { free(s); free(j); return TCL_ERROR; }
    if (j) {
        j->id = thread;
        pthread_mutex_lock(&initLock);
        j->next = joinables; joinables = j;
        pthread_mutex_unlock(&initLock);
    }
    *id = (Tcl_ThreadId)(uintptr_t)thread;
    return TCL_OK;
}
int Tcl_JoinThread(Tcl_ThreadId id, int *result) {
    pthread_t thread = (pthread_t)(uintptr_t)id;
    Joinable **p, *j;
    void *value;
    int rc;
    pthread_mutex_lock(&initLock);
    for (p = &joinables; (j = *p); p = &j->next) {
        if (pthread_equal(j->id, thread)) break;
    }
    if (!j) { pthread_mutex_unlock(&initLock); return TCL_ERROR; }
    *p = j->next;
    pthread_mutex_unlock(&initLock);
    rc = pthread_join(thread, &value);
    if (rc) {
        pthread_mutex_lock(&initLock);
        j->next = joinables; joinables = j;
        pthread_mutex_unlock(&initLock);
        return TCL_ERROR;
    }
    free(j);
    if (result) *result = (int)(intptr_t)value;
    return TCL_OK;
}
