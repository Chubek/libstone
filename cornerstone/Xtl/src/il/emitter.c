#include "pipeline.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "../runtime/xtlmt_heap.h"
#include "../vm/trace_jit.h"

static void reset_unit(Xtl_ILUnit *unit) {
    memset(unit, 0, sizeof(*unit));
    unit->resultTemp = -1;
}

void Xtl_ILUnitInit(Xtl_ILUnit *unit) {
    reset_unit(unit);
    unit->traceCache = Xtl_TraceCacheCreate();
}

void Xtl_ILFreeInsn(Xtl_ILInsn *insn) {
    dt_free(insn->text);
    dt_free(insn->callHead);
    Xtl_ILFreeCommand(insn->callCmd);
}

void Xtl_ILRewind(Xtl_ILUnit *unit, size_t count, int numTmps) {
    if (unit->count > count || unit->numTmps != numTmps)
        Xtl_TraceCacheClear(unit->traceCache);
    while (unit->count > count) {
        Xtl_ILFreeInsn(&unit->insns[--unit->count]);
    }
    unit->numTmps = numTmps;
}

void Xtl_ILUnitFree(Xtl_ILUnit *unit) {
    if (!unit) return;
    Xtl_TraceCacheDestroy(unit->traceCache);
    unit->traceCache = NULL;
    Xtl_ILRewind(unit, 0, 0);
    dt_free(unit->source);
    dt_free(unit->insns);
    reset_unit(unit);
}

int Xtl_ILAllocTemp(Xtl_ILUnit *unit) {
    if (unit->numTmps == INT_MAX) return -1;
    return unit->numTmps++;
}

static int emit(Xtl_ILUnit *unit, Xtl_ILInsn insn) {
    if (unit->count == unit->cap) {
        size_t cap;
        Xtl_ILInsn *storage;
        if (unit->cap > SIZE_MAX / 2 / sizeof(*storage)) return 0;
        cap = unit->cap ? unit->cap * 2 : 8;
        storage = dt_realloc(unit->insns, cap * sizeof(*storage));
        if (!storage) return 0;
        unit->insns = storage;
        unit->cap = cap;
    }
    Xtl_TraceCacheClear(unit->traceCache);
    unit->insns[unit->count++] = insn;
    return 1;
}

static int emit_text(Xtl_ILUnit *unit, Xtl_ILInsn insn, const char *text) {
    if (!text) return 0;
    insn.text = dt_strdup(text);
    if (!insn.text) return 0;
    if (emit(unit, insn)) return 1;
    dt_free(insn.text);
    return 0;
}

int Xtl_ILEmitConst(Xtl_ILUnit *unit, int dst, const char *text, int line) {
    Xtl_ILInsn insn = { .op = XTL_IL_CONST, .dst = dst, .src1 = -1,
                       .src2 = -1, .line = line };
    return emit_text(unit, insn, text);
}

int Xtl_ILEmitVar(Xtl_ILUnit *unit, Xtl_ILOp op, int temp, const char *name,
                  int line) {
    Xtl_ILInsn insn = { .op = op, .dst = -1, .src1 = -1, .src2 = -1,
                       .line = line };
    if (op == XTL_IL_LOADVAR) insn.dst = temp;
    else if (op == XTL_IL_STOREVAR) insn.src1 = temp;
    else return 0;
    return emit_text(unit, insn, name);
}

int Xtl_ILEmitArith(Xtl_ILUnit *unit, Xtl_ILOp op, int dst, int lhs, int rhs,
                    int line) {
    Xtl_ILInsn insn = { .op = op, .dst = dst, .src1 = lhs, .src2 = rhs,
                       .line = line };
    return Xtl_ILIsArithmetic(op) && emit(unit, insn);
}

int Xtl_ILEmitCall(Xtl_ILUnit *unit, int dst, const char *head,
                   const Xtl_Command *cmd, unsigned long version, int line) {
    const char *literal;
    Xtl_ILInsn insn = { .op = XTL_IL_CALL, .dst = dst, .src1 = -1, .src2 = -1,
                       .line = line, .callVersion = version };
    if (!head) return 0;
    insn.callCmd = Xtl_ILCaptureCommand(cmd);
    if (!insn.callCmd) return 0;
    literal = Xtl_ILResolveHead(insn.callCmd);
    if (!literal || strcmp(literal, head) != 0 || !*head) {
        insn.callVersion = 0;
    }
    insn.callHead = dt_strdup(literal ? literal : "");
    if (insn.callHead && emit(unit, insn)) return 1;
    Xtl_ILFreeInsn(&insn);
    return 0;
}

int Xtl_ILEmitReturn(Xtl_ILUnit *unit, int temp, int line) {
    Xtl_ILInsn insn = { .op = XTL_IL_RETURN, .dst = -1, .src1 = temp,
                       .src2 = -1, .line = line };
    return emit(unit, insn);
}

int Xtl_ILEmitJump(Xtl_ILUnit *unit, size_t target, int line) {
    Xtl_ILInsn insn = { .op = XTL_IL_JUMP, .dst = -1, .src1 = -1, .src2 = -1,
                      .line = line, .target = target };
    return emit(unit, insn);
}

int Xtl_ILEmitJumpIfFalse(Xtl_ILUnit *unit, int temp, size_t target, int line) {
    Xtl_ILInsn insn = { .op = XTL_IL_JUMP_IF_FALSE, .dst = -1, .src1 = temp,
                      .src2 = -1, .line = line, .target = target };
    return emit(unit, insn);
}

int Xtl_ILPatchJump(Xtl_ILUnit *unit, size_t pc, size_t target) {
    if (pc >= unit->count || !Xtl_ILIsBranch(unit->insns[pc].op)) return 0;
    Xtl_TraceCacheClear(unit->traceCache);
    unit->insns[pc].target = target;
    return 1;
}

int Xtl_ILEmitDone(Xtl_ILUnit *unit) {
    Xtl_ILInsn insn = { .op = XTL_IL_DONE, .dst = -1, .src1 = -1, .src2 = -1 };
    return emit(unit, insn);
}
