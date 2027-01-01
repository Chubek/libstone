#include "NativeInternal.h"
#include "TargetNative.h"

static void emit_trap(ANOut *out, size_t fn, unsigned *next_label)
{
    unsigned halt = (*next_label)++;
    an_emit(out, AN_EBREAK, AN_ZERO, AN_ZERO, AN_ZERO, 0);
    /* A debugger that advances past EBREAK must not reach the success path. */
    an_label(out, fn, halt);
    an_jump(out, fn, halt);
}

static void select_checked_addsub(ANOut *out, int subtract, unsigned dst,
    unsigned a, unsigned b, size_t fn, unsigned *next_label)
{
    unsigned ok = (*next_label)++;
    an_emit(out, subtract ? AN_SUB : AN_ADD, dst, a, b, 0);

    /* Overflow is the sign bit of:
     *   add: (b ^ result) & (a ^ result)
     *   sub: (b ^ a)      & (a ^ result)
     * Inputs are scratch copies; keep the wrapped result in dst. */
    an_emit(out, AN_XOR, b, b, subtract ? a : dst, 0);
    an_emit(out, AN_XOR, a, a, dst, 0);
    an_emit(out, AN_AND, a, a, b, 0);
    an_emit(out, AN_SLT, a, a, AN_ZERO, 0);
    an_branch(out, 0, a, AN_ZERO, fn, ok);
    emit_trap(out, fn, next_label);
    an_label(out, fn, ok);
}

/* The RV64 LP64 allocator places all parameters in stack homes and assigns
 * local live values only to T4..T6. Caller-saved a0..a7 therefore are free
 * scratch during a selected non-call operation. T3 is reserved by layout
 * and may be clobbered by any taken branch. The software division keeps its
 * persistent state in T0..T2 and a0..a3, never T3 across a transfer. */
static void select_base_div(ANOut *out, unsigned dst, unsigned a, unsigned b,
    int signed_op, int remainder, size_t fn, unsigned *next_label)
{
    const unsigned count = AN_A0, carry = AN_A0 + 1,
        sign_a = AN_A0 + 2, sign_q = AN_A0 + 3;
    unsigned nonzero = (*next_label)++, loop = (*next_label)++,
        take = (*next_label)++, next = (*next_label)++, done = (*next_label)++;
    /* Preserve RV64M total semantics, even on a base-I target. */
    an_branch(out, 1, b, AN_ZERO, fn, nonzero);
    an_emit(out, AN_ADDI, dst, remainder ? a : AN_ZERO, AN_ZERO, remainder ? 0 : -1);
    an_jump(out, fn, done);
    an_label(out, fn, nonzero);
    if (signed_op) {
        unsigned apos = (*next_label)++, bpos = (*next_label)++;
        an_emit(out, AN_SLT, sign_a, a, AN_ZERO, 0);
        an_emit(out, AN_SLT, sign_q, b, AN_ZERO, 0);
        an_branch(out, 0, sign_a, AN_ZERO, fn, apos);
        an_emit(out, AN_SUB, a, AN_ZERO, a, 0); /* Magnitude, including 2^63. */
        an_label(out, fn, apos);
        an_branch(out, 0, sign_q, AN_ZERO, fn, bpos);
        an_emit(out, AN_SUB, b, AN_ZERO, b, 0);
        an_label(out, fn, bpos);
        an_emit(out, AN_XOR, sign_q, sign_q, sign_a, 0);
    }
    an_emit(out, AN_ADDI, dst, AN_ZERO, AN_ZERO, 0);
    an_emit(out, AN_ADDI, count, AN_ZERO, AN_ZERO, 64);
    an_label(out, fn, loop);
    /* Restoring division: shift each remaining numerator bit into the
     * partial remainder, then subtract iff the widened remainder is >= b.
     * Its old sign bit records carry out of the 64-bit shift (the 65th bit).
     * The old remainder is < b, so at most one subtraction is required.
     * The numerator's low bits accumulate the quotient in place. */
    an_emit(out, AN_SLT, carry, dst, AN_ZERO, 0);
    an_emit(out, AN_ADDI, AN_T3, AN_ZERO, AN_ZERO, 63);
    an_emit(out, AN_SRL, AN_T3, a, AN_T3, 0);
    an_emit(out, AN_SLLI, dst, dst, AN_ZERO, 1);
    an_emit(out, AN_OR, dst, dst, AN_T3, 0);
    an_emit(out, AN_SLLI, a, a, AN_ZERO, 1);
    an_branch(out, 1, carry, AN_ZERO, fn, take);
    an_emit(out, AN_SLTU, AN_T3, dst, b, 0);
    an_branch(out, 1, AN_T3, AN_ZERO, fn, next);
    an_label(out, fn, take);
    an_emit(out, AN_SUB, dst, dst, b, 0);
    an_emit(out, AN_ADDI, a, a, AN_ZERO, 1);
    an_label(out, fn, next);
    an_emit(out, AN_ADDI, count, count, AN_ZERO, -1);
    an_branch(out, 1, count, AN_ZERO, fn, loop);
    if (!remainder)
        an_emit(out, AN_ADDI, dst, a, AN_ZERO, 0);
    if (signed_op) {
        an_branch(out, 0, remainder ? sign_a : sign_q, AN_ZERO, fn, done);
        an_emit(out, AN_SUB, dst, AN_ZERO, dst, 0);
    }
    an_label(out, fn, done);
}

static void select_checked_div(ANOut *out, unsigned dst, unsigned a,
    unsigned b, size_t fn, unsigned *next_label)
{
    unsigned trap = (*next_label)++;
    unsigned ok = (*next_label)++;

    /* RISC-V DIV does not trap; guard both zero and INT64_MIN / -1. */
    an_branch(out, 0, b, AN_ZERO, fn, trap);
    an_emit(out, AN_ADDI, dst, b, AN_ZERO, 1);
    an_branch(out, 1, dst, AN_ZERO, fn, ok);
    /* Here b is -1; its low bit shifted to bit 63 is INT64_MIN. */
    an_emit(out, AN_SLLI, dst, b, AN_ZERO, 63);
    an_branch(out, 1, a, dst, fn, ok);
    an_label(out, fn, trap);
    emit_trap(out, fn, next_label);
    an_label(out, fn, ok);
    if (AN_RV64_HAS_M)
        an_emit(out, AN_DIV, dst, a, b, 0);
    else
        select_base_div(out, dst, a, b, 1, 0, fn, next_label);
}

static void select_checked_mul(ANOut *out, unsigned dst, unsigned a,
    unsigned b, size_t fn, unsigned *next_label)
{
    unsigned minus_one = (*next_label)++;
    unsigned trap = (*next_label)++;
    unsigned ok = (*next_label)++;

    an_emit(out, AN_MUL, dst, a, b, 0);
    /* A zero divisor already gives an exact zero product. */
    an_branch(out, 0, b, AN_ZERO, fn, ok);
    an_emit(out, AN_ADDI, AN_T3, AN_ZERO, AN_ZERO, -1);
    an_branch(out, 0, b, AN_T3, fn, minus_one);

    /* A quotient equal to a implies |signed(dst) - a*b| < |b|. The
     * difference is a multiple of 2^64, so it must be zero. Keep dst,
     * clobber b. */
    an_emit(out, AN_DIV, b, dst, b, 0);
    an_branch(out, 0, b, a, fn, ok);
    an_label(out, fn, trap);
    emit_trap(out, fn, next_label);

    an_label(out, fn, minus_one);
    /* Negation overflows only for INT64_MIN (which DIV would leave unchanged).
     * Materialize INT64_MIN here: taken branches clobber T3. */
    an_emit(out, AN_SLLI, AN_T3, b, AN_ZERO, 63);
    an_branch(out, 0, a, AN_T3, fn, trap);
    an_label(out, fn, ok);
}

static void select_base_mul(ANOut *out, unsigned dst, unsigned a,
    unsigned b, size_t fn, unsigned *next_label)
{
    unsigned loop = (*next_label)++;
    unsigned next_bit = (*next_label)++;

    /* Unsigned shift-and-add also gives the signed product modulo 2^64.
     * dst + a*b is invariant modulo 2^64; b becomes zero in <=64 steps.
     * a and b are scratch copies. Taken transfers clobber T3, so
     * rematerialize the shift count at next_bit. */
    an_emit(out, AN_ADDI, dst, AN_ZERO, AN_ZERO, 0);
    an_label(out, fn, loop);
    an_emit(out, AN_ADDI, AN_T3, AN_ZERO, AN_ZERO, 1);
    an_emit(out, AN_AND, AN_T3, b, AN_T3, 0);
    an_branch(out, 0, AN_T3, AN_ZERO, fn, next_bit);
    an_emit(out, AN_ADD, dst, dst, a, 0);
    an_label(out, fn, next_bit);
    an_emit(out, AN_SLLI, a, a, AN_ZERO, 1);
    an_emit(out, AN_ADDI, AN_T3, AN_ZERO, AN_ZERO, 1);
    an_emit(out, AN_SRL, b, b, AN_T3, 0);
    an_branch(out, 1, b, AN_ZERO, fn, loop);
}

static void select_base_checked_mul(ANOut *out, unsigned dst, unsigned a,
    unsigned b, size_t fn, unsigned *next_label)
{
    const unsigned original_a = AN_A0 + 4, original_b = AN_A0 + 5,
        product = AN_A0 + 6;
    unsigned minus_one = (*next_label)++, trap = (*next_label)++,
        restore = (*next_label)++, ok = (*next_label)++;
    an_emit(out, AN_ADDI, original_a, a, AN_ZERO, 0);
    an_emit(out, AN_ADDI, original_b, b, AN_ZERO, 0);
    select_base_mul(out, dst, a, b, fn, next_label);
    an_branch(out, 0, original_b, AN_ZERO, fn, ok);
    an_emit(out, AN_ADDI, AN_T3, AN_ZERO, AN_ZERO, -1);
    an_branch(out, 0, original_b, AN_T3, fn, minus_one);
    /* Exactly the quotient-overflow check used by the M provider. Keep the
     * wrapped product and original multiplicand across software division. */
    an_emit(out, AN_ADDI, product, dst, AN_ZERO, 0);
    an_emit(out, AN_ADDI, a, dst, AN_ZERO, 0);
    an_emit(out, AN_ADDI, b, original_b, AN_ZERO, 0);
    select_base_div(out, dst, a, b, 1, 0, fn, next_label);
    an_branch(out, 0, dst, original_a, fn, restore);
    an_label(out, fn, trap);
    emit_trap(out, fn, next_label);
    an_label(out, fn, minus_one);
    an_emit(out, AN_SLLI, AN_T3, original_b, AN_ZERO, 63);
    an_branch(out, 0, original_a, AN_T3, fn, trap);
    an_jump(out, fn, ok);
    an_label(out, fn, restore);
    an_emit(out, AN_ADDI, dst, product, AN_ZERO, 0);
    an_label(out, fn, ok);
}

/* The caller stages operands and the result in three distinct scratch
 * registers (T0, T1, T2); checked operations may overwrite operand copies. */
void an_select_shift_left_imm(ANOut *out, unsigned dst, unsigned src, unsigned shift)
{
    an_emit(out, shift ? AN_SLLI : AN_ADDI, dst, src, AN_ZERO, (int)shift);
}

int an_select(ANOut *out, ArchMLMIROpcode op, unsigned dst, unsigned a,
    unsigned b, size_t fn, unsigned *next_label)
{
    ANOpcode selected;
    switch (op) {
    case ARCHML_MIR_ADD: selected = AN_ADD; break;
    case ARCHML_MIR_SUB: selected = AN_SUB; break;
    case ARCHML_MIR_MUL:
        if (!AN_RV64_HAS_M) {
            select_base_mul(out, dst, a, b, fn, next_label);
            return 1;
        }
        selected = AN_MUL;
        break;
    /* Total division/remainder use the RV64M edge-case results. */
    case ARCHML_MIR_DIV_S: case ARCHML_MIR_REM_S:
    case ARCHML_MIR_DIV_U: case ARCHML_MIR_REM_U:
        if (!AN_RV64_HAS_M) {
            select_base_div(out, dst, a, b, op == ARCHML_MIR_DIV_S || op == ARCHML_MIR_REM_S,
                            op == ARCHML_MIR_REM_S || op == ARCHML_MIR_REM_U, fn, next_label);
            return 1;
        }
        selected = op == ARCHML_MIR_DIV_S ? AN_DIV : op == ARCHML_MIR_REM_S ? AN_REM :
                   op == ARCHML_MIR_DIV_U ? AN_DIVU : AN_REMU;
        break;
    case ARCHML_MIR_AND: selected = AN_AND; break;
    case ARCHML_MIR_OR: selected = AN_OR; break;
    case ARCHML_MIR_XOR: selected = AN_XOR; break;
    /* RV64 register shifts use the low six bits of the count. */
    case ARCHML_MIR_SHL: selected = AN_SLL; break;
    case ARCHML_MIR_LSHR: selected = AN_SRL; break;
    case ARCHML_MIR_ASHR: selected = AN_SRA; break;
    case ARCHML_MIR_SLT: selected = AN_SLT; break;
    case ARCHML_MIR_ULT: selected = AN_SLTU; break;
    case ARCHML_MIR_EQ:
        /* Normalize the nonzero test, then compute 1 - nonzero. */
        an_emit(out, AN_XOR, dst, a, b, 0);
        an_emit(out, AN_SLTU, dst, AN_ZERO, dst, 0);
        an_emit(out, AN_SUB, dst, AN_ZERO, dst, 0);
        an_emit(out, AN_ADDI, dst, dst, AN_ZERO, 1);
        return 1;
    case ARCHML_MIR_ADD_CHECKED_S:
    case ARCHML_MIR_SUB_CHECKED_S:
        select_checked_addsub(out, op == ARCHML_MIR_SUB_CHECKED_S, dst, a, b,
            fn, next_label);
        return 1;
    case ARCHML_MIR_DIV_CHECKED_S:
        select_checked_div(out, dst, a, b, fn, next_label);
        return 1;
    case ARCHML_MIR_MUL_CHECKED_S:
        if (AN_RV64_HAS_M)
            select_checked_mul(out, dst, a, b, fn, next_label);
        else
            select_base_checked_mul(out, dst, a, b, fn, next_label);
        return 1;
    default:
        return 0;
    }
    an_emit(out, selected, dst, a, b, 0);
    return 1;
}
