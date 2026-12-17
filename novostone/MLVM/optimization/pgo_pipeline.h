#ifndef MLVM_OPTIMIZATION_PGO_PIPELINE_H
#define MLVM_OPTIMIZATION_PGO_PIPELINE_H

#include "pgo.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Place an explicit-CFG function using a v1 profile, lower the placed
 * function to the supported AMD64 subset (see pgo_native.h), and assemble an
 * AMD64 ELF64 relocatable object using the optional Sandstone provider.
 * The exported function symbol is mlvm_pgo_entry with signature
 * int64_t mlvm_pgo_entry(int64_t) under the System V ABI.
 *
 * Returns an owned {status, operation, value, diagnostics} record. Success
 * value is {placement, native, object}; object.bytes holds the complete ELF
 * image. On error, value is null and stage identifies the failed stage
 * ("place", "lower", or "assemble") with its original diagnostics. NULL
 * indicates allocation failure. Arguments remain caller-owned.
 */
mlvm_k_value *mlvm_pgo_compile_amd64(const mlvm_k_value *function,
                                    const mlvm_k_value *profile);

#ifdef __cplusplus
}
#endif

#endif
