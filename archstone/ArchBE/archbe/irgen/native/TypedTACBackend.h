/* ArchML typed TAC to runtime native backend adapter. */
#ifndef ARCHML_TYPED_TAC_BACKEND_H
#define ARCHML_TYPED_TAC_BACKEND_H

#include "Backend.h"
#include "IR.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Compile one function to native assembly. ABI parameters must appear first in
 * block zero, the entry, and are passed in declaration order. Phis must appear
 * first in non-entry blocks and read inputs simultaneously on each edge.
 * The native verifier checks reachability, edges to entry, and dominance.
 *
 * The ABI carries 64-bit bits/uint/sint and permits a void return. All returns
 * must agree in TAC type. A function with no return is void. Internal bool
 * values are canonical 0/1 constants, comparisons, copies, or phi results.
 * Word arithmetic wraps; word bitwise ops use all 64 bits. Equality compares
 * bits, and less-than requires signed or unsigned word operands. Effects,
 * calls, addresses, narrow words, and shifts are not translated.
 *
 * Adapter caps: 256 blocks, 4096 values, 64 ABI parameters, 16384 inputs,
 * and 64 KiB of strings, with an additional verification work budget.
 * Program tables, symbol, and options are borrowed immutable valid storage
 * for the call. Artifact must be empty and is published only on success;
 * release it with archml_backend_artifact_destroy(). The diagnostic is optional.
 * Adapter verification diagnostics use global TAC operation indices; backend
 * diagnostics are forwarded unchanged (MIR coordinates).
 */
ArchMLBackendStatus archml_typed_tac_backend_compile(
    const IR_Program *program, const char *symbol,
    const ArchMLBackendOptions *options, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic);
/* Same input profile; flags are the compile flags defined by Backend.h. */
ArchMLBackendStatus archml_typed_tac_backend_compile_ex(
    const IR_Program *program, const char *symbol,
    const ArchMLBackendOptions *options, unsigned flags, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic);

/* Extended C scalar ABI profile. Signatures are declarations supplied by the
 * frontend, not guessed from a call. Locals/globals use native MIR storage
 * descriptors. Every borrowed table remains immutable for the call.
 *
 * Integers are modular bitvectors internally (1..64 bits; signedness selects
 * comparisons, division, and conversions). ABI parameters/results/arguments
 * are _Bool, 8/16/32/64-bit integers, 64-bit addresses and binary32/binary64.
 * Memory admits 8/16/32/64-bit integers, 64-bit addresses and the two floats.
 * Boolean objects use byte storage. RV64 LP64 FP arithmetic and format/integer
 * conversions require exact declarations of standard soft-float runtime
 * helpers in the environment. The compiler does not implicitly link helpers.
 * Shifts/division require defined C operands;
 * this interface does not define the result for out-of-range shift counts,
 * zero divisors, or signed division overflow. No general aggregate/variadic
 * ABI classification is implied. Explicit effect-token chains (domain zero)
 * serialize memory/calls across control-flow edges. See ArchBE documentation.
 */
typedef struct {
    const char *name;
    IR_Type result;
    const IR_Type *params;
    size_t param_count;
} ArchMLTACImport;
typedef struct {
    const ArchMLTACImport *imports;
    size_t import_count;
    const ArchMLMIRLocal *locals;
    size_t local_count;
    const ArchMLMIRGlobal *globals;
    size_t global_count;
} ArchMLTACEnvironment;
ArchMLBackendStatus archml_typed_tac_backend_compile_c_scalar(
    const IR_Program *program, const char *symbol,
    const ArchMLTACEnvironment *environment,
    const ArchMLBackendOptions *options, unsigned flags,
    ArchMLBackendArtifact *artifact, ArchMLBackendDiagnostic *diagnostic);

#ifdef __cplusplus
}
#endif
#endif
