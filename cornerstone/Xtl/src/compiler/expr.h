#pragma once

#include "xtl.h"

/* Lower the arithmetic subset into an open unit. Return the result temp
 * or -1; the caller rewinds any instructions emitted before a failure. */
int Xtl_LowerArithmetic(Xtl_ILUnit *unit, const char *text, size_t length, int line);

/* Boxed arithmetic fallback shared by expression evaluation and the VM. */
int Xtl_EvalArithmetic(Xtl_Interp *ip, char op, Xtl_Obj *a, Xtl_Obj *b,
                       Xtl_Obj **result);
int Xtl_ExprIntegerTruth(Xtl_Interp *ip, Xtl_Obj *value, int *truth);
