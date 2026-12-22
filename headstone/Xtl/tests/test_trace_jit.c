#include "xtl.h"
#include "../src/vm/trace_jit.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                \
    do {                                                               \
        if (!(condition)) {                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            failures++;                                               \
        }                                                              \
    } while (0)

static void check_dispatch(int native) {
    Xtl_ILUnit unit;
    Xtl_Obj *tmps[5] = {NULL};
    int last = -1;
    int line = 1;
    size_t pc;
    long value = 0;
    char error[128];
    Xtl_TraceStats stats;

    Xtl_ILUnitInit(&unit);
    for (int i = 0; i < 5; i++) CHECK(Xtl_ILAllocTemp(&unit) == i);
    CHECK(Xtl_ILEmitConst(&unit, 0, "0", 1));
    CHECK(Xtl_ILEmitConst(&unit, 1, "-0", 2));
    CHECK(Xtl_ILEmitConst(&unit, 2, "2", 3));
    CHECK(Xtl_ILEmitArith(&unit, XTL_IL_MUL, 3, 0, 2, 4));
    CHECK(Xtl_ILEmitArith(&unit, XTL_IL_SUB, 4, 3, 1, 5));
    CHECK(Xtl_ILEmitDone(&unit));
    CHECK(Xtl_ILVerify(&unit, error, sizeof(error)) == 0);

    tmps[0] = Xtl_NewIntObj(21);
    for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD - 1; i++)
        CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, &line) == 1);
    stats = Xtl_TraceCacheStats(unit.traceCache);
    CHECK(stats.entered == 0);
    pc = Xtl_TraceDispatch(&unit, 1, tmps, &last, &line);
    if (native) {
        CHECK(pc == 5 && last == 4);
        CHECK(line == 5);
        CHECK(strcmp(Xtl_GetString(tmps[1]), "-0") == 0);
        CHECK(Xtl_GetIntFromObj(NULL, tmps[4], &value) == XTL_OK && value == 42);
        stats = Xtl_TraceCacheStats(unit.traceCache);
        CHECK(stats.compiled == 1 && stats.entered == 1 && stats.sideExits == 0);
    } else {
        CHECK(pc == 1 && last == -1 && line == 1);
        CHECK(Xtl_TraceCacheStats(unit.traceCache).entered == 0);
    }

    if (native) {
        Xtl_DecrRefCount(tmps[0]);
        tmps[0] = Xtl_NewIntObj(LONG_MAX);
        Xtl_DecrRefCount(tmps[3]);
        Xtl_DecrRefCount(tmps[4]);
        tmps[3] = tmps[4] = NULL;
        last = 0;
        /* Constants execute before the overflow; the faulting operation
         * remains pending, so the VM owns its result and diagnostics. */
        line = 1;
        CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, &line) == 3);
        CHECK(line == 1);
        CHECK(last == 2 && tmps[3] == NULL && tmps[4] == NULL);
        Xtl_DecrRefCount(tmps[0]);
        tmps[0] = Xtl_NewStringObj("not an integer", -1);
        CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, &line) == 3);
        CHECK(last == 2 && tmps[3] == NULL && tmps[4] == NULL);
        Xtl_DecrRefCount(tmps[0]);
        tmps[0] = Xtl_NewStringObj("21\0suffix", 9);
        CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, &line) == 3);
        CHECK(last == 2 && tmps[3] == NULL && tmps[4] == NULL);
        stats = Xtl_TraceCacheStats(unit.traceCache);
        CHECK(stats.entered == 4 && stats.sideExits == 3);
    }

    for (int i = 0; i < 5; i++) Xtl_DecrRefCount(tmps[i]);
    Xtl_ILUnitFree(&unit);
}

static void check_vm_overflow(int native) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    Xtl_ILUnit *unit;
    Xtl_Obj *value = Xtl_NewIntObj(LONG_MAX);
    char error[128];
    char expected[sizeof(long) * CHAR_BIT + 2];
    Xtl_TraceStats before;

    CHECK(Xtl_SetVar2Ex(ip, "a", NULL, value, 0) == XTL_OK);
    Xtl_DecrRefCount(value);
    snprintf(expected, sizeof(expected), "%lu", (unsigned long)LONG_MAX + 2);
    unit = Xtl_CompileScript(ip, "expr {($a-1)+3}", error, sizeof(error));
    CHECK(unit != NULL);
    if (!unit) {
        Xtl_DeleteInterp(ip);
        return;
    }

    for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD + 2; i++) {
        CHECK(Xtl_ExecUnit(ip, unit) == XTL_OK);
        CHECK(strcmp(Xtl_GetStringResult(ip), expected) == 0);
    }
    before = Xtl_TraceCacheStats(unit->traceCache);
    CHECK((before.entered > 0) == native);
    CHECK(before.sideExits == before.entered);
    CHECK(Xtl_Eval(ip, "set a 10") == XTL_OK);
    CHECK(Xtl_ExecUnit(ip, unit) == XTL_ERROR);
    CHECK(Xtl_TraceCacheStats(unit->traceCache).entered == before.entered);
    Xtl_FreeUnit(unit);
    Xtl_DeleteInterp(ip);
}

static void check_branch(void) {
    Xtl_ILInsn insns[] = {
        {.op = XTL_IL_LOADVAR, .dst = 0, .text = "flag"},
        {.op = XTL_IL_CONST, .dst = 1, .text = "7"},
        {.op = XTL_IL_JUMP_IF_FALSE, .src1 = 0, .line = 3, .target = 5},
        {.op = XTL_IL_JUMP, .target = 5},
        {.op = XTL_IL_CONST, .dst = 2, .text = "99"},
        {.op = XTL_IL_CONST, .dst = 3, .text = "2"},
        {.op = XTL_IL_MUL, .dst = 4, .src1 = 1, .src2 = 3, .line = 7},
        {.op = XTL_IL_DONE},
    };
    Xtl_ILUnit unit = {
        .insns = insns,
        .count = sizeof(insns) / sizeof(*insns),
        .cap = sizeof(insns) / sizeof(*insns),
        .numTmps = 5,
        .resultTemp = -1,
        .traceCache = Xtl_TraceCacheCreate(),
    };
    Xtl_Obj *tmps[5] = {Xtl_NewIntObj(-2)};
    int last = 0;
    int line = 1;
    CHECK(Xtl_ILVerify(&unit, NULL, 0) == 0);
    for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD - 1; i++)
        CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, NULL) == 1);
    CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, &line) == 7);
    CHECK(last == 4 && tmps[2] == NULL && strcmp(Xtl_GetString(tmps[4]), "14") == 0);
    CHECK(line == 7);

    Xtl_DecrRefCount(tmps[0]);
    tmps[0] = Xtl_NewIntObj(0);
    CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, &line) == 5 && last == 1);
    CHECK(line == 3);
    Xtl_DecrRefCount(tmps[0]);
    tmps[0] = Xtl_NewStringObj("true", -1);
    line = 1;
    CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, &line) == 2 && last == 1);
    CHECK(line == 1);
    CHECK(Xtl_TraceCacheStats(unit.traceCache).sideExits == 2);

    Xtl_TraceCacheClear(unit.traceCache);
    Xtl_DecrRefCount(tmps[0]);
    tmps[0] = Xtl_NewIntObj(0);
    for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD - 1; i++) {
        CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, NULL) == 1);
        Xtl_TraceObserveBranch(&unit, 2, 5);
    }
    CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, NULL) == 7 && last == 4);
    Xtl_DecrRefCount(tmps[0]);
    tmps[0] = Xtl_NewIntObj(1);
    CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, NULL) == 3 && last == 1);
    CHECK(Xtl_TraceCacheStats(unit.traceCache).sideExits == 3);

    CHECK(Xtl_ILPatchJump(&unit, 2, unit.count));
    CHECK(Xtl_ILVerify(&unit, NULL, 0) != 0);

    for (int i = 0; i < 5; i++) Xtl_DecrRefCount(tmps[i]);
    Xtl_TraceCacheDestroy(unit.traceCache);
}

static void check_identity(void) {
    Xtl_ILUnit unit;
    Xtl_Obj *tmps[6] = {NULL};
    int last = -1;
    Xtl_ILUnitInit(&unit);
    for (int i = 0; i < 6; i++) CHECK(Xtl_ILAllocTemp(&unit) == i);
    CHECK(Xtl_ILEmitConst(&unit, 0, "0", 1));
    CHECK(Xtl_ILEmitConst(&unit, 1, "0", 1));
    CHECK(Xtl_ILEmitArith(&unit, XTL_IL_ADD, 2, 0, 1, 2));
    CHECK(Xtl_ILEmitArith(&unit, XTL_IL_SUB, 3, 2, 1, 3));
    CHECK(Xtl_ILEmitConst(&unit, 5, "1", 4));
    CHECK(Xtl_ILEmitArith(&unit, XTL_IL_MUL, 4, 3, 5, 5));
    CHECK(Xtl_ILEmitDone(&unit));
    CHECK(Xtl_ILVerify(&unit, NULL, 0) == 0);
    tmps[0] = Xtl_NewIntObj(LONG_MAX);
    for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD; i++)
        Xtl_TraceDispatch(&unit, 1, tmps, &last, NULL);
    CHECK(last == 4);
    long result;
    CHECK(Xtl_GetIntFromObj(NULL, tmps[4], &result) == XTL_OK && result == LONG_MAX);
#ifdef XTL_TEST_DYNAMO
    CHECK(Xtl_TraceCacheStats(unit.traceCache).identities == 3);
#else
    CHECK(Xtl_TraceCacheStats(unit.traceCache).identities == 0);
#endif
    Xtl_DecrRefCount(tmps[0]);
    tmps[0] = Xtl_NewStringObj("not a number", -1);
    last = -1;
    CHECK(Xtl_TraceDispatch(&unit, 1, tmps, &last, NULL) == 2);
    CHECK(last == 1);
    for (int i = 0; i < 6; i++) Xtl_DecrRefCount(tmps[i]);
    Xtl_ILUnitFree(&unit);
}

static void check_backedge(void) {
    Xtl_ILUnit unit;
    Xtl_Obj *tmps[3] = {NULL};
    int last = -1;

    Xtl_ILUnitInit(&unit);
    for (int i = 0; i < 3; i++) CHECK(Xtl_ILAllocTemp(&unit) == i);
    CHECK(Xtl_ILEmitConst(&unit, 0, "6", 1));
    CHECK(Xtl_ILEmitConst(&unit, 1, "7", 2));
    CHECK(Xtl_ILEmitArith(&unit, XTL_IL_MUL, 2, 0, 1, 3));
    CHECK(Xtl_ILEmitJump(&unit, 0, 4));
    CHECK(Xtl_ILEmitDone(&unit));
    CHECK(Xtl_ILVerify(&unit, NULL, 0) == 0);

    for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD - 1; i++)
        CHECK(Xtl_TraceDispatch(&unit, 0, tmps, &last, NULL) == 0 && last == -1);
    /* A completed iteration may return its own entry PC with updated temps.
     * The VM must interpret that PC once before dispatching again. */
    CHECK(Xtl_TraceDispatch(&unit, 0, tmps, &last, NULL) == 0 && last == 2);
    CHECK(strcmp(Xtl_GetString(tmps[2]), "42") == 0);
    Xtl_TraceStats stats = Xtl_TraceCacheStats(unit.traceCache);
    CHECK(stats.entered == 1 && stats.sideExits == 0);

    for (int i = 0; i < 3; i++) Xtl_DecrRefCount(tmps[i]);
    Xtl_ILUnitFree(&unit);
}

static int read_input(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    Xtl_Obj **value = data;
    (void)objc;
    (void)objv;
    Xtl_SetObjResult(ip, *value);
    return XTL_OK;
}

static void check_vm_branch(int native) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    Xtl_ILUnit *unit;
    Xtl_Obj *value = Xtl_NewIntObj(1);
    Xtl_TraceStats before, after;
    char error[128];

    CHECK(Xtl_CreateObjCommand(ip, "traceinput", read_input, &value, NULL) == XTL_OK);
    unit = Xtl_CompileScript(ip, "traceinput", error, sizeof(error));
    CHECK(unit != NULL);
    if (!unit) {
        Xtl_DecrRefCount(value);
        Xtl_DeleteInterp(ip);
        return;
    }
    Xtl_ILRewind(unit, 1, 1); /* Keep the captured CALL and append its consumers. */
    unit->resultTemp = -1;
    for (int i = 1; i < 5; i++) CHECK(Xtl_ILAllocTemp(unit) == i);
    CHECK(Xtl_ILEmitConst(unit, 1, "7", 2));
    CHECK(Xtl_ILEmitJumpIfFalse(unit, 0, 0, 3));
    CHECK(Xtl_ILEmitConst(unit, 2, "2", 4));
    CHECK(Xtl_ILEmitArith(unit, XTL_IL_MUL, 3, 1, 2, 5));
    CHECK(Xtl_ILEmitJump(unit, 7, 6));
    CHECK(Xtl_ILPatchJump(unit, 2, unit->count));
    CHECK(Xtl_ILEmitConst(unit, 4, "13", 7));
    CHECK(Xtl_ILEmitDone(unit));
    CHECK(Xtl_ILOptimize(unit, error, sizeof(error)) == 0);

    for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD + 2; i++) {
        CHECK(Xtl_ExecUnit(ip, unit) == XTL_OK);
        CHECK(strcmp(Xtl_GetStringResult(ip), "14") == 0);
    }
    before = Xtl_TraceCacheStats(unit->traceCache);
    CHECK((before.entered > 0) == native);

    Xtl_DecrRefCount(value);
    value = Xtl_NewIntObj(0);
    CHECK(Xtl_ExecUnit(ip, unit) == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(ip), "13") == 0);
    after = Xtl_TraceCacheStats(unit->traceCache);
    CHECK(after.sideExits == before.sideExits + (size_t)native);

    CHECK(Xtl_Eval(ip, "proc epoch_changed {} {}") == XTL_OK);
    CHECK(Xtl_ExecUnit(ip, unit) == XTL_ERROR);
    CHECK(Xtl_TraceCacheStats(unit->traceCache).entered == after.entered);

    Xtl_DecrRefCount(value);
    Xtl_FreeUnit(unit);
    Xtl_DeleteInterp(ip);
}

static void check_bitwise(int native) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    CHECK(ip != NULL);
    if (!ip) return;
    CHECK(Xtl_Eval(ip, "set a -5; set b 16") == XTL_OK);
    Xtl_ILUnit *unit = Xtl_CompileScript(ip, "expr {($a & 7) | ($b ^ 2)}", NULL, 0);
    CHECK(unit != NULL);
    if (unit) {
        for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD + 2; ++i) {
            CHECK(Xtl_ExecUnit(ip, unit) == XTL_OK);
            CHECK(strcmp(Xtl_GetStringResult(ip), "19") == 0);
        }
        CHECK((Xtl_TraceCacheStats(unit->traceCache).entered > 0) == native);
        Xtl_FreeUnit(unit);
    }
    unit = Xtl_CompileScript(ip, "expr {$a / 3}", NULL, 0);
    CHECK(unit != NULL);
    if (unit) {
        for (int i = 0; i < XTL_TRACE_HOT_THRESHOLD + 2; ++i) {
            CHECK(Xtl_ExecUnit(ip, unit) == XTL_OK);
            CHECK(strcmp(Xtl_GetStringResult(ip), "-2") == 0);
        }
        Xtl_FreeUnit(unit);
    }
    Xtl_DeleteInterp(ip);
}

int main(void) {
    int native = Xtl_TraceNativeAvailable();
    check_dispatch(native);
    check_bitwise(native);
    check_vm_overflow(native);
    if (native) {
        check_identity();
        check_branch();
        check_backedge();
    }
    check_vm_branch(native);
    return failures != 0;
}
