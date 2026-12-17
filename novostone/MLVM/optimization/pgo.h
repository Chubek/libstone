#ifndef MLVM_OPTIMIZATION_PGO_H
#define MLVM_OPTIMIZATION_PGO_H

#include "../kernel.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Place blocks in a single explicit-control-flow ILKERN function:
 *
 *   {name, entry, blocks: [{name, instructions, successors, terminator}, ...]}
 *
 * The entry is the first block. Block names are unique, and successors are
 * ordered, named and distinct. The terminator encodes the same successors:
 *   ret/return                  no successors
 *   jump                        target
 *   br                          operands: [target]
 *   cond_br                     condition, true_target, false_target
 * For cond_br, successors are [true_target, false_target]. Instructions and
 * other fields are preserved. Callers must supply layout-independent
 * instructions and metadata (e.g. label-based, rather than positional, phi
 * inputs). This operation validates layout prerequisites, not instruction
 * semantics or SSA.
 *
 * Import a version 1 profile record:
 *   {version: 1, function: "<name>", entry: "<label>",
 *    successors: {"<label>": ["<target>", ...], ...},
 *    edges: [{from: "<label>", to: "<label>", count: <integer>}, ...]}
 *
 * The profile must declare the exact named CFG, including ordered successors
 * and isolated blocks. Duplicate and non-CFG edges are rejected. Counts are
 * nonnegative signed integers, their sum must fit in long long, and omitted
 * edges weigh zero. Counts are advisory; the profile does not authenticate
 * training runs or bind instruction bodies.
 *
 * Return an owned {status, operation, value, diagnostics} object, or NULL
 * on allocation failure. On error, value is null and the diagnostic code
 * is invalid-cfg or invalid-profile. On success, value holds
 * {function, changed, adjacency_weight_before, adjacency_weight_after}.
 * Weight is the sum of profile counts for edges to the next physical block.
 * The function uses a new order only for a strict increase. Equal-weight
 * candidates are considered in lexical (source, target) order. Separate
 * chains are emitted in the original order of their heads, with entry first.
 * Inputs are borrowed; release the result with mlvm_k_free().
 */
mlvm_k_value *mlvm_pgo_place(const mlvm_k_value *function,
                            const mlvm_k_value *profile);

/*
 * Merge an array of version 1 profiles for the explicit CFG above. Each record
 * must satisfy the placement import rules, and the total of all counts across
 * all records must fit in long long. An empty array yields an empty profile
 * for the given CFG.
 *
 * Return the same owned envelope as placement, with operation "pgo_merge"
 * and the merged version 1 profile directly in value. Successor keys and
 * nonzero edge records are emitted in lexical label and (from, to) order,
 * respectively. Each block's successor array retains its branch order.
 * A validation error returns a null value, with no partial profile.
 */
mlvm_k_value *mlvm_pgo_merge(const mlvm_k_value *function,
                            const mlvm_k_value *profiles);

#ifdef __cplusplus
}
#endif

#endif
