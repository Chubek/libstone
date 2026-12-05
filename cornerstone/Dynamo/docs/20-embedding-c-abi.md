# Dynamo embedding C ABI

`host/include/dynamo/embed.h` exposes a small, versioned C interface in the
existing `ldynamo` static library. Link the CMake `ldynamo` target; CMake
propagates its link dependencies and selects the C++ linker for C consumers.
The header is C11-compatible. The v1 symbols retain their `_v1` suffix, and
`dynamo_embed_abi_version_v1()` returns 1.

## v1: project declarations and SSA structure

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

## v2: canonical dialects and offline replay

`dynamo_embed_abi_version_v2()` returns 2. v2 handles are separate from v1
handles. `dynamo_model_load_v2` accepts a complete `dynamo.semantic-model/v1`
document in canonical field spellings; whitespace and object key ordering are
immaterial. It checks JSON and semantic expression bounds and rejects data
that would be dropped or changed by the canonical model reader. This loads
the operation contract; it does not resolve other project contracts or imports.

`dynamo_model_artifact_v2` retrieves a canonical JSON document, generated C11
header or Markdown reference. Read the owned artifact via
`dynamo_artifact_data_v2`, using the returned byte count. The bytes are immutable
and remain valid until `dynamo_artifact_destroy_v2`, independently of the
model's lifetime.

`dynamo_model_execute_v2` evaluates one named operation in the total scalar
subset described below. Pass one bit pattern per declared operand in declaration
order. It writes the resulting pattern only on success. Its cap (1–100,000
semantic nodes visited) produces `DYNAMO_BUDGET_EXHAUSTED_V2` on exhaustion.
An unsupported operation body returns `DYNAMO_UNSUPPORTED_V2`.

`dynamo_bundle_replay_v2` invokes the same offline bundle reader and replay
engine as `dynamo-bundle`, with recorded trust decisions disabled. A completed
replay returns a JSON report artifact; the status is not a proof verdict.
Inspect the individual verdicts and authorization fields. An import refusal
returns `DYNAMO_REPLAY_REFUSED_V2` and a diagnostic report artifact. Release
that artifact even on refusal.

Calls are synchronous, have no ambient file imports or callbacks, and have
no asynchronous cancellation API. Concurrent calls may read the same immutable
model or artifact; callers synchronize final destruction and use independent
output buffers. Errors use the optional caller-owned buffer convention in v1.

### Generated C11 consumer

The generated header is self-contained and uses the model's operation
declarations. It offers:

- Distinct C handle structs by canonical type, typed input and operation
  builders, and checked generic operation construction. Use a handle only in
  the program that issued it; handles are numeric positions. Builders and
  tables appear in declaration order. A checked builder returns `0` on success
  or a negative status, including `-6` for type/handle or constraint refusal.
- Structural verification and `verify_types`, which also checks producer
  signatures and type constraints. Declare all external inputs before appending
  operations. Legacy untyped builders remain usable for structural consumers.
- A visitor in operation order, with a const declaration and instruction for
  each callback. Return a nonzero status from the visitor to stop traversal;
  do not mutate the program while visiting it.
- Concrete execution of verified straight-line programs whose operations have
  one scalar result and total, pure scalar semantics: 1–64-bit integer and
  bit-vector arithmetic, logic, comparisons, shifts, casts, and conditional
  selection. It returns `-1` for invalid input, `-2` for an unsupported
  operation, and publishes the selected operation result only on success.
  Memory, calls, division/traps, effectful and multi-result operations are not
  executable with this interface. They can still have typed descriptors.
- A versioned serialization layout in `uint64_t` words. The schema digest
  rejects mismatched dialects; it is not an authenticity check. The host
  chooses byte order when storing words on disk. A size query (`NULL` output)
  precedes serialization, and a short output buffer is never written.
  Deserialization validates all words before returning the new program.
  Release programs with the generated destroy function.

These consumers execute the common acyclic handle form, including declarations
tagged `linear`, `tree`, `graph`, `stack`, `register`, `wave`, or a custom
representation. Tags do not describe VM state, CFG edges, or tree bindings;
those structures are outside this generated program format.
