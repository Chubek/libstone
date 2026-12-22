# MLVM completion and evidence

MLVM provides working paths for verified CCAMR IR execution, selected
language and backend operations, and optional external tool integration.
Coverage varies by operation. [coverage.json](coverage.json) records the
catalog status and implementation evidence per operation; an advertised name
alone does not establish support. [capabilities.json](capabilities.json) tracks
integration-level limitations that do not fit into the kernel catalog.
MLVM is not production-complete.

The generated inventory covers 1,389 operations across 387 advertisements.
It classifies 45 as implemented, 653 as limited, 154 as structural,
16 as optional, 3 as metadata-only, and 518 as unavailable. These are source
and dispatch classifications, not counts of tests or of fully conforming
implementations.

## End-to-end evidence

| Test | Boundary exercised | Expected evidence |
|---|---|---|
| `mlvm_libdsl_ccamr` | Firestone LibDSL source and macro expansion → CCAMR source → MLVM CLI semantic IR artifact → verify, lower and execute | Results `42`, `-11`, and the lowest signed 64-bit integer; a malformed expression emits no source and fails. |
| `mlvm_libdsl_vmweave` | Same Firestone source → stack tape; Limestone VMWeave Lua description → STK-00 and generated C → compiled C runtime | Regeneration from STK-00 reproduces the C runtime; the same three tapes return the expected values; malformed expressions and overflowing tape arithmetic fail. Requires the real `vmweave-cli` and a host C compiler. |
| `mlvm_arithmetic_differential` | Firestone expressions → CCAMR execution and generated VMWeave C runtime | Compares both results with independent integer arithmetic on 34 deterministic, bounded cases; requires Python, the CLI, VMWeave and a host C compiler. It does not cover overflow equivalence or general IR interchange. |
| `mlvm_amd64_elf_run` | MLVM BEKERN C ABI → Sandstone assembler → AMD64 ELF relocatable object → host linker → running C caller | An ELF64 `ET_REL` object links successfully with an external tail-jump relocation and gives the expected answers for distinct arguments. Requires Sandstone's AMD64 profile and a native AMD64 Linux toolchain. |
| `mlvm_pgo` | Imported edge-count profile → CFG validation → hot-edge block placement | Improves the fixture's weighted adjacency from 100 to 160 and preserves the return value along both branch paths; rejects stale and malformed profiles. |
| `mlvm_pgo_amd64_run` | Two training shards → merged edge counts → layout → Sandstone AMD64 ELF → host linker and execution | Weighted adjacency improves from 2 to 14, static fallthroughs increase from 1 to 2, and unconditional jumps drop from 2 to 1. Both linked layouts agree with all nine reference results. |
| `mlvm_install_consumer` | Staged installation → independent C11 CMake client → run installed libraries | Rejects an unknown ILKERN kernel, computes a 16-byte aligned frame, and gets the expected PGO diagnostic for a missing function. |

Use the [tutorial](TUTORIAL.md) to reproduce these without the test drivers.
All three tests passed in the standalone AMD64 Linux build using GCC 16.2.1,
the in-tree Limestone generator, and Sandstone's installed assembler SDK.
The host-link test is evidence for this AMD64 System V example. The additional
target names in [TARGETS.md](TARGETS.md) describe different assembler or
instruction-encoding paths with their own evidence.

The integrated Debug suite passed 33 tests with ISL, Sandstone, Xtl and
VMWeave available. A separate GCC ASan/UBSan build passed 28 tests without
those optional providers. Both builds exercised PGO and the installed C11
consumer.

## Boundaries still open

- The CCAMR artifact retains semantic IR. Its inspection records are not a
  generic SSA exchange format, and the checked VMWeave arithmetic example
  has its own instruction semantics and tape. There is no general lowering
  of serialized CCAMR IR to that tape or to native assembly in these examples.
- The Sandstone integration takes assembly text. It does not establish end-to-end
  source-language compilation, ABI conformance or executable linking for every
  advertised target. Target metadata and verified encodings are tracked
  separately from executable artifacts.
- On the ILKERN object-emission bridge, a structured module alone no longer
  reports a successful emission. Supply `assembly` and `target` with a
  Sandstone-enabled build; `result.value.object.bytes` contains the ELF object.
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
