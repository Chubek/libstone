/* test_il.c - Xtl IL conformance tests (AGENTS.md: IL tests).
 *
 * Covers IL construction/verification/printing, the constant-fold rewrite
 * (fires + must-not-fire), lowering, VM execution, eval-vs-IL equivalence,
 * proc compilation, guard invalidation, profiling with hot callbacks,
 * variable traces, rename, and parse introspection.
 */
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "xtl.h"
#include "../src/il/il.h"

static int g_failures = 0;

#define CHECK(cond, label)                                              \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("FAIL: %s (line %d)\n", label, __LINE__);             \
            g_failures++;                                               \
        }                                                               \
    } while (0)

/* Build the unit for `set a 20; set b 22; expr {$a+$b}` by hand. */
static void build_add(Xtl_ILUnit *unit) {
    int t0, t1, t2, t3, t4;
    Xtl_ILUnitInit(unit);
    t0 = Xtl_ILAllocTemp(unit);
    t1 = Xtl_ILAllocTemp(unit);
    t2 = Xtl_ILAllocTemp(unit);
    t3 = Xtl_ILAllocTemp(unit);
    t4 = Xtl_ILAllocTemp(unit);
    Xtl_ILEmitConst(unit, t0, "20", 1);
    Xtl_ILEmitVar(unit, XTL_IL_STOREVAR, t0, "a", 1);
    Xtl_ILEmitConst(unit, t1, "22", 1);
    Xtl_ILEmitVar(unit, XTL_IL_STOREVAR, t1, "b", 1);
    Xtl_ILEmitVar(unit, XTL_IL_LOADVAR, t2, "a", 1);
    Xtl_ILEmitVar(unit, XTL_IL_LOADVAR, t3, "b", 1);
    Xtl_ILEmitArith(unit, XTL_IL_ADD, t4, t2, t3, 1);
    unit->resultTemp = t4;
    Xtl_ILEmitDone(unit);
}

static void test_build_verify_print(void) {
    Xtl_ILUnit unit;
    char errbuf[256];
    char dump[2048];
    build_add(&unit);
    CHECK(Xtl_ILVerify(&unit, errbuf, sizeof(errbuf)) == 0, "verify valid");
    CHECK(Xtl_ILPrint(&unit, dump, sizeof(dump)) > 0, "print valid");
    CHECK(strstr(dump, "add t2, t3") != NULL, "dump shows add");
    Xtl_ILUnitFree(&unit);
}

static void test_verify_rejects(void) {
    Xtl_ILUnit unit;
    char errbuf[256];
    int t0;
    /* Missing done terminator. */
    Xtl_ILUnitInit(&unit);
    t0 = Xtl_ILAllocTemp(&unit);
    Xtl_ILEmitConst(&unit, t0, "1", 1);
    CHECK(Xtl_ILVerify(&unit, errbuf, sizeof(errbuf)) != 0,
          "verify rejects missing done");
    Xtl_ILEmitDone(&unit);
    CHECK(Xtl_ILVerify(&unit, errbuf, sizeof(errbuf)) == 0,
          "verify accepts after done");
    /* Temp redefinition. */
    Xtl_ILEmitConst(&unit, t0, "2", 1);
    CHECK(Xtl_ILVerify(&unit, errbuf, sizeof(errbuf)) != 0,
          "verify rejects redefinition");
    Xtl_ILUnitFree(&unit);
    /* Out-of-range temp. */
    Xtl_ILUnitInit(&unit);
    Xtl_ILEmitConst(&unit, 99, "1", 1);
    Xtl_ILEmitDone(&unit);
    CHECK(Xtl_ILVerify(&unit, errbuf, sizeof(errbuf)) != 0,
          "verify rejects bad temp");
    Xtl_ILUnitFree(&unit);
    Xtl_ILUnitInit(&unit);
    t0 = Xtl_ILAllocTemp(&unit);
    Xtl_ILEmitArith(&unit, XTL_IL_ADD, t0, t0, t0, 1);
    Xtl_ILEmitDone(&unit);
    CHECK(Xtl_ILVerify(&unit, errbuf, sizeof(errbuf)) != 0,
          "verify rejects use before definition");
    Xtl_ILUnitFree(&unit);
}

static void test_fold(void) {
    Xtl_ILUnit unit;
    int t0, t1, t2;
    Xtl_ILUnitInit(&unit);
    t0 = Xtl_ILAllocTemp(&unit);
    t1 = Xtl_ILAllocTemp(&unit);
    t2 = Xtl_ILAllocTemp(&unit);
    Xtl_ILEmitConst(&unit, t0, "2", 1);
    Xtl_ILEmitConst(&unit, t1, "3", 1);
    Xtl_ILEmitArith(&unit, XTL_IL_MUL, t2, t0, t1, 1);
    Xtl_ILEmitDone(&unit);
    CHECK(Xtl_ILFoldConsts(&unit) == 1, "fold fires");
    CHECK(unit.insns[2].op == XTL_IL_CONST, "folded to const");
    CHECK(strcmp(unit.insns[2].text, "6") == 0, "fold value 6");
    Xtl_ILUnitFree(&unit);
    /* Must not fire across variables. */
    Xtl_ILUnitInit(&unit);
    t0 = Xtl_ILAllocTemp(&unit);
    t1 = Xtl_ILAllocTemp(&unit);
    t2 = Xtl_ILAllocTemp(&unit);
    Xtl_ILEmitVar(&unit, XTL_IL_LOADVAR, t0, "x", 1);
    Xtl_ILEmitConst(&unit, t1, "3", 1);
    Xtl_ILEmitArith(&unit, XTL_IL_ADD, t2, t0, t1, 1);
    Xtl_ILEmitDone(&unit);
    CHECK(Xtl_ILFoldConsts(&unit) == 0, "no fold over variables");
    CHECK(unit.insns[2].op == XTL_IL_ADD, "add preserved");
    Xtl_ILUnitFree(&unit);

    /* A failed machine-width fold leaves the original operation intact. */
    {
        char limit[sizeof(long) * CHAR_BIT + 2];
        snprintf(limit, sizeof(limit), "%ld", LONG_MAX);
        Xtl_ILUnitInit(&unit);
        t0 = Xtl_ILAllocTemp(&unit);
        t1 = Xtl_ILAllocTemp(&unit);
        t2 = Xtl_ILAllocTemp(&unit);
        Xtl_ILEmitConst(&unit, t0, limit, 1);
        Xtl_ILEmitConst(&unit, t1, "1", 1);
        Xtl_ILEmitArith(&unit, XTL_IL_ADD, t2, t0, t1, 1);
        Xtl_ILEmitDone(&unit);
        CHECK(Xtl_ILFoldConsts(&unit) == 0, "overflow does not fold");
        CHECK(unit.insns[2].op == XTL_IL_ADD, "overflowing operation preserved");
        Xtl_ILUnitFree(&unit);
    }
}

static void test_pipeline(void) {
    Xtl_ILUnit unit;
    char errbuf[256];
    char dump[512];
    char prefix[8];
    int t0, t1, t2;
    int length;
    Xtl_ILUnitInit(&unit);
    t0 = Xtl_ILAllocTemp(&unit);
    Xtl_ILEmitConst(&unit, t0, "speculative", 1);
    Xtl_ILRewind(&unit, 0, 0);
    CHECK(unit.count == 0 && unit.numTmps == 0, "rewind discards emission");
    t0 = Xtl_ILAllocTemp(&unit);
    t1 = Xtl_ILAllocTemp(&unit);
    t2 = Xtl_ILAllocTemp(&unit);
    Xtl_ILEmitConst(&unit, t0, "7", 2);
    Xtl_ILEmitConst(&unit, t1, "5", 2);
    Xtl_ILEmitArith(&unit, XTL_IL_SUB, t2, t0, t1, 2);
    Xtl_ILEmitDone(&unit);
    CHECK(Xtl_ILOptimize(&unit, errbuf, sizeof(errbuf)) == 0,
          "pipeline verifies and optimizes");
    CHECK(unit.count == 2 && unit.numTmps == 1, "dead input temps removed");
    CHECK(unit.insns[0].dst == 0 && unit.insns[0].line == 2,
          "surviving temp canonicalized with its source line");
    length = Xtl_ILPrint(&unit, NULL, 0);
    CHECK(length == Xtl_ILPrint(&unit, dump, sizeof(dump)),
          "dump size query matches full dump");
    CHECK(length == Xtl_ILPrint(&unit, prefix, sizeof(prefix)),
          "truncated dump reports full size");
    CHECK(prefix[sizeof(prefix) - 1] == '\0' &&
          strncmp(prefix, dump, sizeof(prefix) - 1) == 0,
          "truncated dump retains prefix and NUL");
    CHECK(strstr(dump, "t0 = const \"2\" @2") != NULL, "dump folded result");
    Xtl_ILUnitFree(&unit);
}

static void test_call_capture(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    Xtl_ILUnit *unit;
    char dump[1024];
    char errbuf[256];
    unit = Xtl_CompileScript(ip, "source -encoding utf-8 {file with spaces};"
                                "package require $dynamic; $command x",
                             errbuf, sizeof(errbuf));
    CHECK(unit != NULL, "compile captured commands");
    if (unit) {
        CHECK(Xtl_DumpUnit(unit, dump, sizeof(dump)) > 0, "dump captured calls");
        CHECK(strstr(dump, "[import \"file with spaces\"]") != NULL,
              "literal source dependency");
        CHECK(strstr(dump, "[import \"$dynamic\"]") == NULL,
              "dynamic package is not a literal dependency");
        CHECK(strstr(dump, "call \"$command\", \"x\" @1") != NULL,
              "dynamic dispatch has no static version guard");
        Xtl_FreeUnit(unit);
    }
    Xtl_DeleteInterp(ip);
}

/* Eval-vs-IL equivalence over scripts both paths accept. */
static void check_equiv(const char *script, const char *expected) {
    Xtl_Interp *a = Xtl_CreateInterp();
    Xtl_Interp *b = Xtl_CreateInterp();
    int rca = Xtl_Eval(a, script);
    int rcb = Xtl_EvalIL(b, script);
    const char *ra = Xtl_GetStringResult(a);
    const char *rb = Xtl_GetStringResult(b);
    char label[512];
    snprintf(label, sizeof(label), "equiv rc: %s", script);
    CHECK(rca == rcb, label);
    snprintf(label, sizeof(label), "equiv value: %s", script);
    CHECK(strcmp(ra, rb) == 0, label);
    if (expected) {
        snprintf(label, sizeof(label), "equiv expected: %s", script);
        CHECK(strcmp(ra, expected) == 0, label);
    }
    Xtl_DeleteInterp(a);
    Xtl_DeleteInterp(b);
}

static void test_equivalence(void) {
    check_equiv("set a 20; set b 22; expr {$a+$b}", "42");
    check_equiv("expr {2+3*4}", "14");
    check_equiv("expr {9223372036854775807 + 1}", "9223372036854775808");
    check_equiv("expr {2.5 * (0x4 + 0.0)}", "10.0");
    check_equiv("expr {1 ? {chosen} : [error unselected]}", "chosen");
    check_equiv("rename expr oldExpr; proc expr args {return replacement}; expr {2+3}",
                 "replacement");
    check_equiv("set x 10; set x", "10");
    check_equiv("set s hello; set s", "hello");
    check_equiv("set x {5}; expr {$x*2}", "10");
    check_equiv("proc add {a b} {expr $a+$b}; add 20 22", "42");
    check_equiv("set i 0; while {$i < 3} {set i [expr {$i+1}]}; set i", "3");
    check_equiv("set x 10; if {$x > 5} {set y yes} else {set y no}; set y",
                "yes");
    check_equiv("set sum 0; foreach i {1 2 3} {set sum [expr $sum+$i]}; set sum",
                "6");
    check_equiv("return 7", "7");
    check_equiv("return {2 + 3}; error unreachable", "2 + 3");
    check_equiv("return -code ok hello", "hello");
    check_equiv("set a [expr 2+3]; set a", "5");
    check_equiv("puts hi", "");
    check_equiv("", "");
}

static void test_proc_units(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    Xtl_ILUnit *unit;
    char errbuf[256];
    Xtl_Obj *add, *a, *b;
    Xtl_Obj *argv[3];
    int rc;
    Xtl_Eval(ip, "proc add {a b} {expr $a+$b}");
    unit = Xtl_CompileProc(ip, "add", errbuf, sizeof(errbuf));
    CHECK(unit != NULL, "compile proc");
    CHECK(!Xtl_UnitIsStale(ip, unit), "fresh unit");
    add = Xtl_NewStringObj("add", -1);
    a = Xtl_NewIntObj(20);
    b = Xtl_NewIntObj(22);
    argv[0] = add;
    argv[1] = a;
    argv[2] = b;
    rc = Xtl_ExecProcUnit(ip, unit, "add", 3, argv);
    CHECK(rc == XTL_OK, "exec proc unit");
    CHECK(strcmp(Xtl_GetStringResult(ip), "42") == 0, "proc unit value");
    Xtl_DecrRefCount(add);
    Xtl_DecrRefCount(a);
    Xtl_DecrRefCount(b);
    /* Redefining the proc stales the unit. */
    Xtl_Eval(ip, "proc add {a b} {expr {$a-$b}}");
    CHECK(Xtl_UnitIsStale(ip, unit), "stale after redefine");
    CHECK(Xtl_ExecUnit(ip, unit) == XTL_ERROR, "stale exec fails");
    Xtl_FreeUnit(unit);
    Xtl_DeleteInterp(ip);
}

static void test_incomplete_script(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    CHECK(Xtl_EvalIL(ip, "set first done;\nset next {") == XTL_ERROR,
          "IL evaluation reports a malformed suffix");
    CHECK(Xtl_GetErrorLine(ip) == 2, "IL evaluation preserves the syntax error line");
    CHECK(Xtl_Eval(ip, "set first") == XTL_OK &&
          strcmp(Xtl_GetStringResult(ip), "done") == 0,
          "commands preceding the syntax error still run");
    Xtl_DeleteInterp(ip);
}

static void test_guards(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    Xtl_ILUnit *unit;
    char errbuf[256];
    unsigned long v0, v1, epoch0;
    CHECK(Xtl_CommandVersion(ip, "nosuchcmd") == 0, "unknown version 0");
    v0 = Xtl_CommandVersion(ip, "expr");
    CHECK(v0 > 0, "builtin version nonzero");
    epoch0 = Xtl_GuardEpoch(ip);
    Xtl_Eval(ip, "proc foo {} {return 1}");
    CHECK(Xtl_CommandVersion(ip, "foo") == 1, "first version 1");
    CHECK(Xtl_GuardEpoch(ip) == epoch0 + 1, "epoch moves on define");
    Xtl_Eval(ip, "proc foo {} {return 2}");
    CHECK(Xtl_CommandVersion(ip, "foo") == 2, "redefine bumps version");
    v1 = Xtl_VarEpoch(ip);
    Xtl_Eval(ip, "set g 1");
    CHECK(Xtl_VarEpoch(ip) == v1 + 1, "global write bumps var epoch");
    unit = Xtl_CompileScript(ip, "expr {1+1}", errbuf, sizeof(errbuf));
    CHECK(unit != NULL, "compile script");
    CHECK(!Xtl_UnitIsStale(ip, unit), "unit fresh");
    Xtl_Eval(ip, "set g 2");
    CHECK(Xtl_UnitIsStale(ip, unit), "stale after global write");
    Xtl_FreeUnit(unit);
    /* rename moves versions + epoch. */
    Xtl_Eval(ip, "proc bar {} {return 3}");
    CHECK(Xtl_Eval(ip, "rename bar baz") == XTL_OK, "rename works");
    CHECK(strcmp(Xtl_GetStringResult(ip), "") == 0, "rename empty result");
    CHECK(Xtl_Eval(ip, "baz") == XTL_OK, "renamed callable");
    CHECK(Xtl_CommandVersion(ip, "baz") > 0, "renamed has version");
    CHECK(Xtl_CommandVersion(ip, "bar") == 0, "old name gone");
    CHECK(Xtl_Eval(ip, "rename nosuch x") == XTL_ERROR,
          "rename missing errors");
    Xtl_DeleteInterp(ip);
}

static int g_hot_fired = 0;
static void hot_cb(Xtl_Interp *ip, const char *command,
                   unsigned long count, void *clientData) {
    (void)ip;
    (void)clientData;
    if (strcmp(command, "set") == 0 && count == 3) g_hot_fired = 1;
}

static void test_profile(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    Xtl_ProfileEnable(ip, 1);
    Xtl_ProfileHotCallback(ip, hot_cb, 3, NULL);
    Xtl_Eval(ip, "set a 1; set b 2; set c 3; expr {$a}");
    CHECK(Xtl_ProfileCount(ip, "set") == 3, "profile set count");
    CHECK(Xtl_ProfileCount(ip, "expr") == 1, "profile expr count");
    CHECK(Xtl_ProfileCount(ip, "nosuch") == 0, "profile zero");
    CHECK(g_hot_fired, "hot callback fired");
    Xtl_ProfileReset(ip);
    CHECK(Xtl_ProfileCount(ip, "set") == 0, "profile reset");
    Xtl_DeleteInterp(ip);
}

static int g_trace_fired = 0;
static void trace_cb(void *cd, Xtl_Interp *ip, const char *var,
                     const char *elem, const char *op) {
    (void)cd;
    (void)ip;
    (void)elem;
    if (strcmp(var, "watched") == 0 && strcmp(op, "write") == 0) {
        g_trace_fired++;
    }
}

static void test_traces(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    CHECK(Xtl_TraceVarC(ip, "watched", "w", trace_cb, NULL) == XTL_OK,
          "trace var C");
    CHECK(Xtl_TraceVarC(ip, "watched", "r", trace_cb, NULL) == XTL_ERROR,
          "read trace rejected");
    Xtl_Eval(ip, "set watched 1; set watched 2");
    CHECK(g_trace_fired == 2, "C trace fired twice");
    CHECK(Xtl_UntraceVarC(ip, "watched", "w", trace_cb, NULL) ==
          XTL_OK, "untrace");
    Xtl_Eval(ip, "set watched 3");
    CHECK(g_trace_fired == 2, "untraced stays silent");
    /* Tcl-level traces. */
    CHECK(Xtl_Eval(ip, "proc logger {args} {set ::logged 1}") == XTL_OK,
          "logger proc");
    CHECK(Xtl_Eval(ip, "trace add variable tlog write logger") == XTL_OK,
          "trace add");
    CHECK(Xtl_Eval(ip, "set tlog x") == XTL_OK, "traced write");
    CHECK(Xtl_Eval(ip, "set logged") == XTL_OK, "logger ran");
    CHECK(strcmp(Xtl_GetStringResult(ip), "1") == 0, "logged value");
    CHECK(Xtl_Eval(ip, "trace info variable tlog") == XTL_OK,
          "trace info");
    CHECK(strstr(Xtl_GetStringResult(ip), "logger") != NULL,
          "trace info names logger");
    CHECK(Xtl_Eval(ip, "trace remove variable tlog write logger") == XTL_OK,
          "trace remove");
    CHECK(Xtl_Eval(ip, "unset logged; trace add variable tlog read logger; set tlog; set logged")
           == XTL_OK && strcmp(Xtl_GetStringResult(ip), "1") == 0,
           "Tcl read trace fires");
    Xtl_DeleteInterp(ip);
}

static void test_introspection(void) {
    Xtl_Script sc;
    char *err = NULL;
    const char *head;
    Xtl_ScriptInit(&sc);
    CHECK(Xtl_ParseScript("set a 1; expr {$a}", 18, &sc, &err) == 0,
          "parse ok");
    CHECK(sc.ncmds == 2, "two commands");
    head = Xtl_CommandHead(&sc.cmds[0]);
    CHECK(head && strcmp(head, "set") == 0, "head set");
    CHECK(sc.cmds[1].loc.line == 1, "location line");
    Xtl_ScriptFree(&sc);
    CHECK(Xtl_ParseScript("set a {1", 8, &sc, &err) != 0,
          "parse error detected");
    CHECK(err != NULL, "parse error message");
    Xtl_FreeParseError(err);
    Xtl_ScriptFree(&sc);
}

static void test_dump(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    Xtl_ILUnit *unit;
    char errbuf[256];
    int need;
    char dump[2048];
    unit = Xtl_CompileScript(ip, "set a 1", errbuf, sizeof(errbuf));
    CHECK(unit != NULL, "compile for dump");
    need = Xtl_DumpUnit(unit, NULL, 0);
    CHECK(need > 0 && need < (int)sizeof(dump), "dump size query");
    Xtl_DumpUnit(unit, dump, sizeof(dump));
    CHECK(strstr(dump, "call \"set\"") != NULL, "dump shows guarded set dispatch");
    Xtl_FreeUnit(unit);
    Xtl_DeleteInterp(ip);
}

int main(void) {
    test_build_verify_print();
    test_verify_rejects();
    test_fold();
    test_pipeline();
    test_call_capture();
    test_equivalence();
    test_proc_units();
    test_incomplete_script();
    test_guards();
    test_profile();
    test_traces();
    test_introspection();
    test_dump();
    if (g_failures == 0) {
        printf("all IL tests passed\n");
        return 0;
    }
    printf("%d IL test(s) failed\n", g_failures);
    return 1;
}
