#include <tcl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            exit(EXIT_FAILURE);                                                 \
        }                                                                       \
    } while (0)

static void check_eval(Tcl_Interp *interp, const char *script, const char *expected) {
    int status = Tcl_Eval(interp, script);
    const char *result = Tcl_GetStringResult(interp);
    if (status != TCL_OK || strcmp(result, expected) != 0) {
        fprintf(stderr, "%s: returned %d and \"%s\", expected \"%s\"\n",
                script, status, result, expected);
        exit(EXIT_FAILURE);
    }
}

static int provide_invalid(void *data, Tcl_Interp *interp, int objc,
                           Tcl_Obj *const objv[]) {
    (void)data;
    (void)objc;
    (void)objv;
    return Tcl_PkgProvide(interp, "invalidLoaded", "2..1");
}

static void check_packages(void) {
    Tcl_Interp *interp = Tcl_CreateInterp();
    Tcl_Interp *other = Tcl_CreateInterp();
    CHECK(interp && other);
    CHECK(strcmp(Tcl_PkgPresent(interp, "Tcl", TCL_VERSION, 0), TCL_PATCH_LEVEL) == 0);
    const int contents = 3;
    const void *data = NULL;
    CHECK(Tcl_PkgProvideEx(interp, "demo", "1.2.0+build", &contents) == TCL_OK);
    CHECK(Tcl_PkgProvide(interp, "demo", "1.2") == TCL_OK);
    CHECK(strcmp(Tcl_PkgRequireEx(interp, "demo", "1.1", 0, &data), "1.2.0+build") == 0);
    CHECK(data == &contents);
    CHECK(Tcl_PkgPresentEx(interp, "demo", "2", 0, &data) == NULL && data == &contents);
    CHECK(Tcl_PkgRequire(interp, "demo", "1.1", 1) == NULL);
    CHECK(strstr(Tcl_GetStringResult(interp), "need exactly 1.1"));
    CHECK(Tcl_PkgPresent(other, "demo", NULL, 0) == NULL);
    CHECK(Tcl_PkgProvide(interp, "demo", "2.0") == TCL_ERROR);
    /* Tcl's C provide accepts an unchecked first version; the script command
     * validates it, and subsequent C provides validate the stored value. */
    CHECK(Tcl_PkgProvideEx(interp, "invalid", "2..1", &contents) == TCL_OK);
    data = NULL;
    CHECK(strcmp(Tcl_PkgPresentEx(interp, "invalid", NULL, 0, &data), "2..1") == 0);
    CHECK(data == &contents);
    CHECK(Tcl_PkgProvide(interp, "invalid", "1") == TCL_ERROR);
    CHECK(strstr(Tcl_GetStringResult(interp), "2..1"));
    data = &contents;
    CHECK(Tcl_PkgPresentEx(interp, "invalid", "1", 0, &data) == NULL);
    CHECK(data == &contents);
    check_eval(interp, "catch {package provide scriptInvalid 2..1}", "1");
    Tcl_CreateObjCommand(interp, "provideInvalid", provide_invalid, NULL, NULL);
    check_eval(interp, "package ifneeded invalidLoaded 1 {provideInvalid}", "");
    CHECK(Tcl_PkgRequire(interp, "invalidLoaded", NULL, 0) == NULL);
    CHECK(strstr(Tcl_GetStringResult(interp), "expected version number but got \"2..1\""));
    CHECK(Tcl_PkgPresent(interp, "invalidLoaded", NULL, 0) == NULL);

    Tcl_Obj *requirements[] = {Tcl_NewStringObj("2", -1), Tcl_NewStringObj("1.2.0-1.2", -1)};
    Tcl_IncrRefCount(requirements[0]);
    Tcl_IncrRefCount(requirements[1]);
    CHECK(Tcl_PkgRequireProc(interp, "demo", 2, requirements, &data) == TCL_OK);
    CHECK(strcmp(Tcl_GetStringResult(interp), "1.2.0+build") == 0 && data == &contents);
    Tcl_DecrRefCount(requirements[0]);
    Tcl_DecrRefCount(requirements[1]);

    check_eval(interp, "package vcompare 1.2b3 1.2", "-1");
    check_eval(interp, "package vcompare 1.99999999999999999999 1.99999999999999999998", "1");
    check_eval(interp, "package vsatisfies 1.2b1 1.2", "1");
    check_eval(interp, "package vsatisfies 2.0a1 1.2-2", "0");
    check_eval(interp, "package ifneeded pending 1.2 {package provide pending 1.2}", "");
    CHECK(Tcl_PkgPresent(interp, "pending", NULL, 0) == NULL);
    check_eval(interp, "package require pending 1.0", "1.2");
    check_eval(interp, "package versions pending", "1.2");
    check_eval(interp, "package forget pending", "");
    check_eval(interp, "package provide pending", "");
    check_eval(interp, "package ifneeded preferTest 1.2 {package provide preferTest 1.2}", "");
    check_eval(interp, "package ifneeded preferTest 1.3b1 {package provide preferTest 1.3b1}", "");
    if (!getenv("TCL_PKG_PREFER_LATEST")) {
        check_eval(interp, "package require preferTest", "1.2");
        check_eval(interp, "package forget preferTest", "");
        check_eval(interp, "package ifneeded preferTest 1.2 {package provide preferTest 1.2}", "");
        check_eval(interp, "package ifneeded preferTest 1.3b1 {package provide preferTest 1.3b1}", "");
    }
    check_eval(interp, "package prefer latest; package require preferTest", "1.3b1");

    check_eval(interp, "package ifneeded broken 1.0 {package provide broken 1.1}", "");
    CHECK(Tcl_PkgRequire(interp, "broken", "1", 0) == NULL);
    CHECK(strstr(Tcl_GetStringResult(interp), "provided instead"));
    CHECK(Tcl_PkgPresent(interp, "broken", NULL, 0) == NULL);
    check_eval(interp, "package ifneeded cyclic 1 {package require cyclic}", "");
    CHECK(Tcl_PkgRequire(interp, "cyclic", NULL, 0) == NULL);
    CHECK(strstr(Tcl_GetStringResult(interp), "circular package dependency"));

    check_eval(interp, "proc findPkg {name args} {package provide $name 2}; package unknown findPkg", "");
    check_eval(interp, "package require {name with spaces} 2-", "2");
    Tcl_DeleteInterp(other);
    Tcl_DeleteInterp(interp);
}

struct TestEvent {
    Tcl_Event event;
    int id;
};

static int order[16];
static unsigned order_length;

static int record_event(Tcl_Event *event, int flags) {
    const struct TestEvent *test = (const struct TestEvent *)event;
    if (!(flags & TCL_WINDOW_EVENTS)) return 0;
    order[order_length++] = test->id;
    if (test->id == 0) CHECK(Tcl_DoOneEvent(TCL_WINDOW_EVENTS | TCL_DONT_WAIT) == 1);
    return 1;
}

static void queue_event(int id, int position) {
    struct TestEvent *test = Tcl_Alloc(sizeof(*test));
    test->id = id;
    test->event.proc = record_event;
    Tcl_QueueEvent(&test->event, position);
}

static int delete_by_id(Tcl_Event *event, void *client_data) {
    return ((struct TestEvent *)event)->id == *(int *)client_data;
}

static void count_call(void *client_data) {
    ++*(int *)client_data;
}

static void schedule_idle(void *client_data) {
    ++*(int *)client_data;
    Tcl_DoWhenIdle(count_call, client_data);
}

static void check_events(void) {
    queue_event(3, TCL_QUEUE_TAIL);
    queue_event(1, TCL_QUEUE_MARK);
    queue_event(2, TCL_QUEUE_MARK);
    queue_event(0, TCL_QUEUE_HEAD | TCL_QUEUE_ALERT_IF_EMPTY);
    queue_event(99, TCL_QUEUE_TAIL);
    int unwanted = 99;
    Tcl_DeleteEvents(delete_by_id, &unwanted);
    CHECK(Tcl_ServiceEvent(TCL_TIMER_EVENTS) == 0 && order_length == 0);
    while (Tcl_DoOneEvent(TCL_WINDOW_EVENTS | TCL_DONT_WAIT)) {}
    CHECK(order_length == 4 && order[0] == 0 && order[1] == 1 && order[2] == 2 && order[3] == 3);

    int timers = 0, idle = 0, cancelled = 0;
    Tcl_DoWhenIdle(schedule_idle, &idle);
    Tcl_DoWhenIdle(count_call, &idle);
    Tcl_DoWhenIdle(count_call, &cancelled);
    Tcl_DoWhenIdle(count_call, &cancelled);
    Tcl_CancelIdleCall(count_call, &cancelled);
    Tcl_TimerToken old = Tcl_CreateTimerHandler(0, count_call, &cancelled);
    Tcl_DeleteTimerHandler(old);
    Tcl_TimerToken now = Tcl_CreateTimerHandler(0, count_call, &timers);
    Tcl_DeleteTimerHandler(old);
    CHECK(now != NULL && Tcl_DoOneEvent(TCL_DONT_WAIT) == 1 && timers == 1 && idle == 0);
    Tcl_DeleteTimerHandler(now);
    CHECK(Tcl_DoOneEvent(TCL_IDLE_EVENTS) == 1 && idle == 2);
    CHECK(Tcl_DoOneEvent(TCL_IDLE_EVENTS) == 1 && idle == 3);
    CHECK(Tcl_DoOneEvent(TCL_IDLE_EVENTS) == 0 && cancelled == 0);

    long long before = Tcl_GetMonotonicTime();
    CHECK(Tcl_CreateTimerHandlerMicroSeconds(3000, count_call, &timers) != NULL);
    CHECK(Tcl_DoOneEvent(TCL_TIMER_EVENTS) == 1 && timers == 2);
    CHECK(Tcl_GetMonotonicTime() - before >= 3000);
    CHECK(Tcl_DoOneEvent(0) == 0);
}

static void check_script_events(void) {
    Tcl_Interp *interp = Tcl_CreateInterp();
    CHECK(interp);
    check_eval(interp, "set log {}; "
                      "set timer [after 0 {append log timer}]; "
                      "set idle [after idle {append log idle}]; "
                      "list [after info $timer] [after info $idle]",
               "{{append log timer} timer} {{append log idle} idle}");
    check_eval(interp, "expr {[llength [after info]] == 2}", "1");
    check_eval(interp, "after 1; set log", "");
    check_eval(interp, "update idletasks; set log", "idle");
    check_eval(interp, "update; set log", "idletimer");
    check_eval(interp, "after info", "");
    check_eval(interp, "catch {after info $timer}", "1");
    check_eval(interp, "catch {after 9223372036854775807 {}} message; set message",
               "time too far away");

    check_eval(interp, "set id [after idle {append log cancelled}]; after cancel $id; "
                      "after 0 append log cancelled; after cancel append log cancelled; "
                      "update; set log",
               "idletimer");
    check_eval(interp, "set nested {}; "
                      "after 0 {append nested a; after 0 {append nested b}; "
                      "update; append nested c}; update; set nested",
               "abc");
    check_eval(interp, "set globalValue before; "
                      "proc waitForValue {} {set globalValue local; "
                      "after 1 {set globalValue after}; vwait globalValue; set globalValue}; "
                      "list [waitForValue] $globalValue",
               "local after");
    check_eval(interp, "after 0 {set globalValue after}; vwait globalValue", "");
    check_eval(interp, "after idle {unset globalValue}; vwait globalValue", "");
    check_eval(interp, "namespace eval demo {}; "
                      "after 0 {set ::demo::a(key) value}; vwait demo::a(key); "
                      "set ::demo::a(key)",
               "value");
    check_eval(interp, "after 0 {set outer 1; after 0 {set inner 1}; vwait inner; set outer 2}; "
                      "vwait outer; set outer",
               "2");
    check_eval(interp, "namespace eval gone {variable x 0}; "
                      "namespace eval gone {after 0 {namespace delete ::gone}; "
                      "set status [catch {vwait ::gone::x}]; set x 1; set status}",
               "1");
    check_eval(interp, "catch {vwait never} message; set message",
               "can't wait for variable(s)/channel(s): would wait forever");

    check_eval(interp, "proc bgerror {message} {set ::background $message}; "
                      "after 0 {error {timer failed}}; vwait background; set background",
               "timer failed");
    check_eval(interp, "after idle {set external handled}; set preserved saved", "saved");
    CHECK(Tcl_DoOneEvent(TCL_IDLE_EVENTS) == 1);
    CHECK(strcmp(Tcl_GetStringResult(interp), "saved") == 0);
    check_eval(interp, "set external", "handled");
    check_eval(interp, "after 0 {error {should be cancelled}}; "
                      "after idle {error {should also be cancelled}}; list",
               "");
    Tcl_DeleteInterp(interp);
    CHECK(Tcl_DoOneEvent(TCL_DONT_WAIT) == 0);
}

int main(void) {
    check_packages();
    check_events();
    check_script_events();
    return EXIT_SUCCESS;
}
