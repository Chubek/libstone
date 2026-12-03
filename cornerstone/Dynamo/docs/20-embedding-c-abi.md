# Dynamo embedding C ABI v1

`host/include/dynamo/embed.h` exposes a small, versioned C interface in the
existing `ldynamo` static library. Link the CMake `ldynamo` target; CMake
propagates its link dependencies and selects the C++ linker for C consumers.
The header is C11-compatible. Every exported symbol has a `_v1` suffix, and
`dynamo_embed_abi_version_v1()` returns 1. This is a platform C ABI, not a
cross-platform binary serialization format.

The caller supplies the project name, kind, control source and optional facet
sources in memory. The builder parses and normalizes declarations; it does not
load a manifest, execute scripts, or validate external contracts. The returned
opaque model owns its data and must be released with `dynamo_model_destroy_v1`.
Inspection strings are borrowed until that destruction; never free or modify
them. Models are immutable; callers must synchronize destruction with all use.
All pointers must refer to valid objects for their indicated sizes and all input
strings except the length-delimited JSON must be NUL-terminated.

Functions return explicit status codes. Optional error buffers require either
`NULL, 0` or a writable nonempty buffer; messages are truncated and terminated.
Output handles and pointers are cleared on failure when supplied; the SSA
diagnostic count is cleared on entry and populated on structural rejection.
SSA verification accepts the existing `dynamo.ssa-program.v1` JSON format and
checks the supported structural subset only. A successful check is not a proof
of equivalence, semantic correctness, or project-specific contracts; no proof
or execution API is exposed. Parse failures and structural diagnostics return
`DYNAMO_INVALID_PROGRAM_V1`; the diagnostic count is zero for parse failures.
The ABI provides only the first diagnostic message, not structured locations.
