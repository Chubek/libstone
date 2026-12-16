#include "xtl_tcl_async.h"

#include <assert.h>
#include <string.h>

static Tcl_AsyncHandler first, second;
static char order[16];
static int count;

static int event_seen(void *data, Tcl_Interp *interp, int code) {
    (void)interp;
    ++*(int *)data;
    return code;
}

static int oldest(void *data, Tcl_Interp *interp, int code) {
    (void)data;
    (void)interp;
    order[count++] = 'a';
    assert(!Tcl_AsyncReady());
    assert(Tcl_AsyncInvoke(interp, code) == code);
    return code + 1;
}

static int newest(void *data, Tcl_Interp *interp, int code) {
    (void)data;
    (void)interp;
    order[count++] = 'b';
    if (count == 1) Tcl_AsyncMark(first);
    Tcl_AsyncDelete(second);
    return code + 1;
}

int main(void) {
    Tcl_Interp *ip = Tcl_CreateInterp();
    assert(Tcl_SetRecursionLimit(ip, 0) == 1000);
    assert(Tcl_SetRecursionLimit(ip, 25) == 1000);
    assert(Tcl_SetRecursionLimit(ip, 0) == 25);
    first = Tcl_AsyncCreate(oldest, NULL);
    second = Tcl_AsyncCreate(newest, NULL);
    assert(!Tcl_AsyncReady());
    assert(Tcl_AsyncMarkFromSignal(second, 2));
    assert(Tcl_AsyncReady());
    assert(Tcl_AsyncInvoke(ip, 3) == 5);
    assert(!strcmp(order, "ba"));
    assert(!Tcl_AsyncReady());
    Tcl_AsyncMark(first);
    Tcl_AsyncDelete(first);
    assert(!Tcl_AsyncReady());
    int observed = 0;
    Tcl_AsyncHandler boundary = Tcl_AsyncCreate(event_seen, &observed);
    Tcl_AsyncMark(boundary);
    assert(Tcl_Eval(ip, "set async_test value") == TCL_OK);
    assert(observed == 1 && !Tcl_AsyncReady());
    Tcl_AsyncMark(boundary);
    assert(Xtl_EvalIL(ip, "expr {1 + 2}") == XTL_OK);
    assert(observed == 2 && !Tcl_AsyncReady());
    Tcl_AsyncDelete(boundary);
    Tcl_DeleteInterp(ip);
    return 0;
}
