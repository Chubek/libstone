#include "pipeline.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>

int Xtl_ILInferInteger(const Xtl_ILInsn *insn, long *value) {
    char *end;
    long number;
    if (insn->op != XTL_IL_CONST || !insn->text) return 0;
    errno = 0;
    number = strtol(insn->text, &end, 10);
    if (end == insn->text || *end != '\0' || errno == ERANGE) return 0;
    *value = number;
    return 1;
}

int Xtl_ILCheckedArith(Xtl_ILOp op, long a, long b, long *value) {
    switch (op) {
        case XTL_IL_ADD:
            if ((b > 0 && a > LONG_MAX - b) ||
                (b < 0 && a < LONG_MIN - b)) return 0;
            *value = a + b;
            return 1;
        case XTL_IL_SUB:
            if ((b > 0 && a < LONG_MIN + b) ||
                (b < 0 && a > LONG_MAX + b)) return 0;
            *value = a - b;
            return 1;
        case XTL_IL_MUL:
            if (a > 0) {
                if (b > LONG_MAX / a || b < LONG_MIN / a) return 0;
            } else if (a < 0) {
                if ((b > 0 && a < LONG_MIN / b) ||
                    (b < 0 && a < LONG_MAX / b)) return 0;
            }
            *value = a * b;
            return 1;
        default:
            return 0;
    }
}
