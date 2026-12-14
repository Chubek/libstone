#include "xtl_tcl_thread.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

enum { WORKERS = 4, LOOPS = 5000 };
static Tcl_Mutex mutex;
static Tcl_Condition condition;
static Tcl_ThreadDataKey key;
static int ready, go, count;
static int callbackOrder[2], callbackCount;

static void handler(void *data) {
    callbackOrder[callbackCount++] = (int)(intptr_t)data;
}
static Tcl_ThreadCreateType worker(void *arg) {
    int *local = Tcl_GetThreadData(&key, sizeof(*local));
    assert(local && *local == 0);
    *local = (int)(intptr_t)arg;
    assert(Tcl_GetThreadData(&key, sizeof(*local)) == local);
    Tcl_MutexLock(&mutex);
    ++ready;
    Tcl_ConditionNotify(&condition);
    while (!go) Tcl_ConditionWait(&condition, &mutex, NULL);
    Tcl_MutexUnlock(&mutex);
    for (int i = 0; i < LOOPS; ++i) {
        Tcl_MutexLock(&mutex);
        Tcl_MutexLock(&mutex);
        ++count;
        Tcl_MutexUnlock(&mutex);
        Tcl_MutexUnlock(&mutex);
    }
    assert(*local == (int)(intptr_t)arg);
    Tcl_ExitThread((int)(intptr_t)arg);
    TCL_THREAD_CREATE_RETURN;
}
int main(void) {
    Tcl_ThreadId ids[WORKERS];
    int *local = Tcl_GetThreadData(&key, sizeof(*local));
    int result;
    assert(local && *local == 0);
    *local = 123;
    Tcl_CreateThreadExitHandler(handler, (void *)(intptr_t)1);
    Tcl_CreateThreadExitHandler(handler, (void *)(intptr_t)2);
    for (int i = 0; i < WORKERS; ++i)
        assert(Tcl_CreateThread(&ids[i], worker, (void *)(intptr_t)(i + 1),
                                TCL_THREAD_STACK_DEFAULT,
                                TCL_THREAD_JOINABLE) == TCL_OK);
    Tcl_MutexLock(&mutex);
    Tcl_MutexLock(&mutex);
    while (ready != WORKERS) Tcl_ConditionWait(&condition, &mutex, NULL);
    go = 1;
    Tcl_ConditionNotify(&condition);
    Tcl_MutexUnlock(&mutex);
    Tcl_MutexUnlock(&mutex);
    for (int i = 0; i < WORKERS; ++i) {
        assert(Tcl_JoinThread(ids[i], &result) == TCL_OK);
        assert(result == i + 1);
        assert(Tcl_JoinThread(ids[i], &result) == TCL_ERROR);
    }
    assert(count == WORKERS * LOOPS);
    assert(*local == 123);
    Tcl_MutexLock(&mutex);
    Tcl_ConditionWait2(&condition, &mutex, 1000);
    Tcl_MutexUnlock(&mutex);
    Tcl_ConditionFinalize(&condition);
    Tcl_MutexFinalize(&mutex);
    assert(!condition && !mutex);
    Tcl_FinalizeThread();
    assert(callbackCount == 2 && callbackOrder[0] == 2 && callbackOrder[1] == 1);
    local = Tcl_GetThreadData(&key, sizeof(*local));
    assert(local && *local == 0);
    Tcl_FinalizeThread();
    puts("thread API passed");
    return 0;
}
