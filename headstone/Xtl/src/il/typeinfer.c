#include "pipeline.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>

int Xtl_ILInferInteger(const Xtl_ILInsn *insn, long *value) {
    char *end;
    long number;
    if (insn->op != XTL_IL_CONST || !insn->text) return 0;
    /* Tcl treats leading zeroes, radix prefixes and other numeric spellings
     * differently from decimal strtol. Leave these to the authoritative VM. */
    const char *p = insn->text;
    if (*p == '-') ++p;
    if (!*p || (*p == '0' && p[1])) return 0;
    for (; *p; ++p) if (*p < '0' || *p > '9') return 0;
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
        case XTL_IL_DIV:
        case XTL_IL_MOD: {
            if (!b || (a == LONG_MIN && b == -1)) return 0;
            long q = a / b, r = a % b;
            /* Tcl uses floor division and divisor-signed remainder. */
            if (r && ((r < 0) != (b < 0))) { --q; r += b; }
            *value = op == XTL_IL_DIV ? q : r;
            return 1;
        }
        case XTL_IL_AND: *value = a & b; return 1;
        case XTL_IL_OR: *value = a | b; return 1;
        case XTL_IL_XOR: *value = a ^ b; return 1;
        default:
            return 0;
    }
}
