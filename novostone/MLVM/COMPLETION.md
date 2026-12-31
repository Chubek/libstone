# MLVM completion and evidence

MLVM provides working paths for verified CCAMR IR execution, selected
language and backend operations, and optional external tool integration.
Coverage varies by operation. [coverage.json](coverage.json) records the
catalog status and implementation evidence per operation; an advertised name
alone does not establish support. [capabilities.json](capabilities.json) tracks
integration-level limitations that do not fit into the kernel catalog.
MLVM is not production-complete.

The inventory counts in [coverage.json](coverage.json) describe source and
dispatch coverage. The per-operation notes give supported inputs and provider
requirements.

## End-to-end evidence

| Test | Boundary exercised | Expected evidence |
|---|---|---|
| `mlvm_libdsl_ccamr` | Firestone LibDSL source and macro expansion → CCAMR source → MLVM CLI semantic IR artifact → verify, lower and execute | Results `42`, `-11`, and the lowest signed 64-bit integer; a malformed expression emits no source and fails. |
| `mlvm_libdsl_vmweave` | Same Firestone source → stack tape; Limestone VMWeave Lua description → STK-00 and generated C → compiled C runtime | Regeneration from STK-00 reproduces the C runtime; the same three tapes return the expected values; malformed expressions and overflowing tape arithmetic fail. Requires the real `vmweave-cli` and a host C compiler. |
| `mlvm_arithmetic_differential` | Firestone expressions → CCAMR execution and generated VMWeave C runtime | Compares both results with independent integer arithmetic on 34 deterministic, bounded cases; requires Python, the CLI, VMWeave and a host C compiler. It does not cover overflow equivalence or general IR interchange. |
| `mlvm_extens1bl_cli`, `mlvm_interop_script`, `mlvm_ilkern` | Extens1bl sessions → native MLVM registry functions | Checks compile-time verification and dialect registration for each enabled interpreter; exercises DOMIL script expansion with computed symbols and assembly output. |
| `mlvm_amd64_elf_run` | MLVM BEKERN C ABI → Sandstone assembler → AMD64 ELF relocatable object → host linker → running C caller | An ELF64 `ET_REL` object links successfully with an external tail-jump relocation and gives the expected answers for distinct arguments. Requires Sandstone's AMD64 profile and a native AMD64 Linux toolchain. |
| `mlvm_pgo` | Imported edge-count profile → CFG validation → hot-edge block placement | Improves the fixture's weighted adjacency from 100 to 160 and preserves the return value along both branch paths; rejects stale and malformed profiles. |
| `mlvm_pgo_amd64_run` | Two training shards → merged edge counts → layout → Sandstone AMD64 ELF → host linker and execution | Weighted adjacency improves from 2 to 14, static fallthroughs increase from 1 to 2, and unconditional jumps drop from 2 to 1. Both linked layouts agree with all nine reference results. |
| `mlvm_install_consumer` | Staged installation → independent C11 CMake client → run installed libraries | Rejects an unknown ILKERN kernel, computes a 16-byte aligned frame, and gets the expected PGO diagnostic for a missing function. |
| `mlvm_amd64_aggregate_abi` and `mlvm_amd64_call_oracle` | Explicit C-layout signature → register/stack assignment and frame-slot entry/call/return lowering → independent native C callers and callees | Mixed INTEGER/SSE aggregates, whole-value spill, hidden result pointers, variadic AL, aligned i128 and odd-sized memory chunks. No x87/vector ABI or frontend layout claim. |
| `mlvm_shiba_amd64_abi` (optional Shiba30 SDK) | Checked target C23 type graph → owned MLVM signature → BEKERN classification | Mixed and nested aggregate offsets, hidden result pointer, array parameter adjustment, variadic register counts; rejects unsupported or absent representation. The native oracle also executes a wrapper generated from the same graph with independent C callers/callees. |

Use the [tutorial](TUTORIAL.md) to reproduce these without the test drivers.
The host-link test covers the AMD64 System V example. The additional
target names in [TARGETS.md](TARGETS.md) describe different assembler or
instruction-encoding paths with their own evidence.

## Boundaries still open

- The CCAMR artifact retains semantic IR. Its inspection records are not a
  generic SSA exchange format, and the checked VMWeave arithmetic example
  has its own instruction semantics and tape. There is no general lowering
  of serialized CCAMR IR to that tape or to native assembly in these examples.
- The Sandstone integration assembles the native backend's rendered machine
  instructions or explicit assembly text. The verified paths do not establish
  general source-language compilation, ABI conformance or executable linking for every
  advertised target. Target metadata and verified encodings are tracked
  separately from executable artifacts.
- To emit an ELF object, supply selected `instructions` or `assembly` and a
  `target` with a Sandstone-enabled build; `result.value.object.bytes` contains
  the object. High-level typed input needs lowering before the native emission
  stage. MuLL and Limestone consume a shared scalar block within their
  respective type and opcode subsets.
- DOMIL source import expands trusted Extens1bl blocks. Includes, macros,
  conditional directives and full textual module serialization are unavailable.
- PGO records edge counts in a bounded reference evaluator and emits native
  AMD64 from a narrow scalar CFG. Native instrumentation, sampling, body
  identity, and general IR code generation remain open. So do a full pass
  manager, a typed optimization pipeline, and proofs for memory, floating-point
  or undefined behavior.
- Heterogeneous plans, language/runtime dialects, and optimization kernels
  have different support levels. See [DIALECTS.md](DIALECTS.md),
  [CONCURRENCY.md](CONCURRENCY.md) and [SUPEROPTIMIZER.md](SUPEROPTIMIZER.md)
  for their current contracts and limitations.
- Optional tools and providers are explicitly selected or discovered at
  build or run time. A test requiring a missing tool is inapplicable to that
  build; it is not evidence that the underlying feature passed.
