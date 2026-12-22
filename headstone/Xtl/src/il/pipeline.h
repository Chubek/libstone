#pragma once

#include "il.h"

/* Parsed operand capture preserves word boundaries, segment kinds, expansion
 * flags and source locations for replay by the runtime. */
int Xtl_ILCheckCapture(const Xtl_Command *cmd);
Xtl_Command *Xtl_ILCaptureCommand(const Xtl_Command *cmd);
void Xtl_ILFreeCommand(Xtl_Command *cmd);
void Xtl_ILFreeInsn(Xtl_ILInsn *insn);

/* Operand roles shared by verification and optimization. */
typedef struct {
    unsigned hasDst : 1;
    unsigned hasSrc1 : 1;
    unsigned hasSrc2 : 1;
} Xtl_ILOperands;

Xtl_ILOperands Xtl_ILBindOperands(Xtl_ILOp op);
int Xtl_ILIsArithmetic(Xtl_ILOp op);
char Xtl_ILArithmeticChar(Xtl_ILOp op);
const char *Xtl_ILArithmeticName(Xtl_ILOp op);
int Xtl_ILIsBranch(Xtl_ILOp op);
int Xtl_ILHasBranches(const Xtl_ILUnit *unit);
int Xtl_ILInferInteger(const Xtl_ILInsn *insn, long *value);
int Xtl_ILCheckedArith(Xtl_ILOp op, long a, long b, long *value);
const char *Xtl_ILResolveHead(const Xtl_Command *cmd);
const Xtl_WordSeg *Xtl_ILLiteralWord(const Xtl_Word *word);
int Xtl_ILCheckCall(const Xtl_ILInsn *insn);
const Xtl_WordSeg *Xtl_ILImportTarget(const Xtl_ILInsn *insn);
int Xtl_ILResultEscapes(const Xtl_ILUnit *unit);
void Xtl_ILMinimize(Xtl_ILUnit *unit);
void Xtl_ILCanonicalize(Xtl_ILUnit *unit);
