#pragma once

#include "xtl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XTL_IL_CONST,
    XTL_IL_LOADVAR,
    XTL_IL_STOREVAR,
    XTL_IL_ADD,
    XTL_IL_SUB,
    XTL_IL_MUL,
    XTL_IL_DIV,
    XTL_IL_MOD,
    XTL_IL_AND,
    XTL_IL_OR,
    XTL_IL_XOR,
    XTL_IL_CALL,
    XTL_IL_RETURN,
    XTL_IL_JUMP,
    XTL_IL_JUMP_IF_FALSE,
    XTL_IL_DONE
} Xtl_ILOp;

typedef struct {
    Xtl_ILOp op;
    int dst;
    int src1;
    int src2;
    int line;
    char *text;
    char *callHead;
    Xtl_Command *callCmd;
    unsigned long callVersion;
    size_t target;
} Xtl_ILInsn;

struct Xtl_ILUnit {
    Xtl_ILInsn *insns;
    size_t count;
    size_t cap;
    int numTmps;
    int resultTemp;
    unsigned long guardEpoch;
    unsigned long varEpoch;
    char *source;
    struct Xtl_TraceCache *traceCache;
};

void Xtl_ILUnitInit(Xtl_ILUnit *unit);
void Xtl_ILUnitFree(Xtl_ILUnit *unit);
/* Discard a speculative emission suffix, releasing all owned operands. */
void Xtl_ILRewind(Xtl_ILUnit *unit, size_t count, int numTmps);
int Xtl_ILAllocTemp(Xtl_ILUnit *unit);
/* Emitters return nonzero on success, without appending on failure. */
int Xtl_ILEmitConst(Xtl_ILUnit *unit, int dst, const char *text, int line);
int Xtl_ILEmitVar(Xtl_ILUnit *unit, Xtl_ILOp op, int temp, const char *name,
                  int line);
int Xtl_ILEmitArith(Xtl_ILUnit *unit, Xtl_ILOp op, int dst, int lhs, int rhs,
                    int line);
int Xtl_ILEmitCall(Xtl_ILUnit *unit, int dst, const char *head,
                   const Xtl_Command *cmd, unsigned long version, int line);
int Xtl_ILEmitReturn(Xtl_ILUnit *unit, int temp, int line);
/* Branch destinations are absolute instruction indices. A conditional jumps
 * when its integer operand is zero. Neither changes the unit's result. */
int Xtl_ILEmitJump(Xtl_ILUnit *unit, size_t target, int line);
int Xtl_ILEmitJumpIfFalse(Xtl_ILUnit *unit, int temp, size_t target, int line);
int Xtl_ILPatchJump(Xtl_ILUnit *unit, size_t pc, size_t target);
int Xtl_ILEmitDone(Xtl_ILUnit *unit);

int Xtl_ILVerify(const Xtl_ILUnit *unit, char *error, size_t errorSize);
int Xtl_ILPrint(const Xtl_ILUnit *unit, char *buffer, size_t bufferSize);
/* Rewrites only non-overflowing operations on known integer constants. */
int Xtl_ILFoldConsts(Xtl_ILUnit *unit);
int Xtl_ILOptimize(Xtl_ILUnit *unit, char *error, size_t errorSize);
int Xtl_ILCallGuardsMatch(Xtl_Interp *ip, const Xtl_ILUnit *unit);

#ifdef __cplusplus
}
#endif
