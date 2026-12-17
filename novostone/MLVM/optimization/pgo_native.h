#ifndef MLVM_OPTIMIZATION_PGO_NATIVE_H
#define MLVM_OPTIMIZATION_PGO_NATIVE_H

#include "pgo.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Lower an explicit CFG in its supplied block order to AMD64 Intel assembly.
 * The exported System V symbol mlvm_pgo_entry takes and returns a signed i64.
 * The only parameter is named by a nonempty string in params. Every block
 * has an empty instructions array. cond_br tests that parameter for nonzero;
 * ret/return has a value field containing an i64 integer or the parameter name.
 *
 * Returns an owned {status, operation, value, diagnostics} record, or NULL
 * on allocation failure. On success, value contains {assembly,
 * conditional_branches, unconditional_jumps, fallthroughs}. The counts are
 * static counts of emitted branches, emitted jumps, and physical CFG
 * fallthrough edges. On error, value is null and the diagnostic code is
 * unsupported-function. The function is borrowed; release the result with
 * mlvm_k_free().
 *
 * A caller may assemble the result using BEKERN build_binary with
 * target "amd64" and format "elf".
 */
mlvm_k_value *mlvm_pgo_emit_amd64(const mlvm_k_value *function);

#ifdef __cplusplus
}
#endif

#endif
