#ifndef MLVM_OPTIMIZATION_PGO_TRAIN_H
#define MLVM_OPTIMIZATION_PGO_TRAIN_H

#include "../kernel.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Execute a function in the explicit CFG format documented in pgo.h.
 * The params array must contain exactly one nonempty argument name. Each
 * block must have empty instructions. A cond_br tests that named argument
 * for nonzero; ret/return yields an i64 literal or the named argument.
 * Jump and br targets follow the same rules as in pgo.h. All blocks must
 * be valid, including unreachable ones.
 *
 * Each element of inputs is a signed i64 argument for a fresh execution.
 * max_steps is nonnegative and limits block visits per execution, including
 * the return block. An empty input array is valid.
 *
 * Returns an owned {status, operation, value, diagnostics} envelope with
 * operation "pgo_train". On success, value is {profile, returns}: profile
 * is a v1 profile as documented in pgo.h, with untraversed edges omitted;
 * returns contains the return values in input order. On any failure, value
 * is null and diagnostics identifies invalid-cfg, invalid-inputs,
 * invalid-budget, budget-exceeded or count-overflow.
 *
 * Inputs are borrowed. Release the result with mlvm_k_free(); NULL denotes
 * a resource failure.
 */
mlvm_k_value *mlvm_pgo_train(const mlvm_k_value *function,
                            const mlvm_k_value *inputs, long long max_steps);

#ifdef __cplusplus
}
#endif

#endif
