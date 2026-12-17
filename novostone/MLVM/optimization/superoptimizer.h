#ifndef MLVM_OPTIMIZATION_SUPEROPTIMIZER_H
#define MLVM_OPTIMIZATION_SUPEROPTIMIZER_H

#include "../kernel.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure bit-vector expressions are integer literals, nonempty string variable
 * names, or objects containing exactly {"op": ..., "operands": [a, b]}.
 * Ops: add, sub, mul, and, or, xor, shl, shr (logical). Both operands and
 * results are reduced modulo 2^width; shifts by at least width return zero.
 * Width is 1..32. Each expression is limited to 63 nodes and equivalence
 * is checked over at most 4096 assignments to the union of its variables.
 *
 * Inputs are borrowed. Results are owned objects, freed with mlvm_k_free;
 * NULL denotes an allocation failure.
 *
 * Proof status is "proved", "disproved", "unsupported" (outside the grammar
 * or width), or "budget_exceeded". A completed check reports
 * "assignments_checked"; a disproved check also reports "counterexample"
 * (variable bindings), "left_value", and "right_value".
 *
 * Rewrite uses the same semantics and limits. It searches constants,
 * existing subexpressions and single operations on input leaves and shift
 * immediates, accepting only strictly lower cost and exhaustive equality.
 * Cost is additive: leaves 0, shifts/bitwise 1, add/sub 2, and mul 4.
 * Status is "rewritten", "unchanged", "unsupported", or "budget_exceeded".
 * Completed searches report "expression", "original_cost", "cost",
 * "assignments_checked", and "candidates_checked".
 */
mlvm_k_value *mlvm_superopt_prove(unsigned width, const mlvm_k_value *lhs,
                                 const mlvm_k_value *rhs);
mlvm_k_value *mlvm_superopt_rewrite(unsigned width, const mlvm_k_value *expression);

#ifdef __cplusplus
}
#endif

#endif
