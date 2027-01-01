#ifndef MLVM_BEKERN_H
#define MLVM_BEKERN_H

#include "native_modules.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Run a BEKERN kernel, with or without the "domainlet." prefix.
   Payload and options are borrowed objects; NULL is accepted for either.
   The caller owns the returned envelope and frees it with mlvm_k_free().
   Returns NULL for an unknown kernel, non-object arguments, or allocation failure.

   With Sandstone support, bekern.codegen.binary_encoding/build_binary also
   accepts assembly, target (amd64, aarch64, riscv64), and the optional format
   (bin by default, or elf for a relocatable object) and syntax (the target
   default when omitted, e.g. "att" on AMD64). The owned result.value contains
   bytes and hex. Pass trusted assembly: Sandstone preprocessing
   supports the directives enabled in the separately configured assembler.

   For codegen.calling_convention, abi "amd64-sysv" selects the integer/SSE
   scalar and explicit aggregate layout profile. See AMD64-C-ABI.md for
   request schemas, split register/stack locations, sret, variadic AL and
   checked frame-slot-based lower_call/lower_return emission. Stack offsets
   are from the caller's RSP immediately before CALL. The caller must honor
   stack_allocation, alignment and the documented frame/caller-save contract.
   For codegen.emission/emit_prologue and emit_epilogue, the same ABI selects
   Intel-syntax frame-pointer sequences. frame_size must be a nonnegative
   multiple of 16 fitting signed imm32; the enclosing allocator preserves
   other callee-saved registers. */
mlvm_k_value *mlvm_bekern_run(const char *name, const mlvm_k_value *payload,
                              const mlvm_k_value *options);

#ifdef __cplusplus
}
#endif

#endif
