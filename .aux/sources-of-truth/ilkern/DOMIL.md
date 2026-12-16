# DomIL Through ILKERN Domainlets

DomIL should be implemented as a kernel-composed intermediate language rather
than a single monolithic IR package.  The existing `ilkern` tree already has the
right shape for that: core values, blocks, regions, modules, typed IR, SSA,
dataflow analysis, graph views, dialect conversion, optimization, verification,
lowering, compute IR, projection profiles, and backend-facing bridges.  The
implementation problem is therefore less "design one IR" and more "define stable
contracts between small IR kernels, then let frontend and backend domainlets
attach to those contracts."

This document is the *kernel-composition* view of DomIL.  The authoritative
system description lives in `$DWHOME/.agents/DOMIL.md` (the C++ host built on
`fekern` / `langsys` / `bekern` via bindlets) and `$DWHOME/.agents/DOMIL-EXTRA.md`
(the textual assembly surface: directives, data emission, Lua `ldomil`
metaprogramming, and host C/Rust APIs).  `ilkern` is the connective tissue that
lets those layers agree on one neutral JSON module shape.

## Kernel-Composition Model

Every ILKERN domainlet is an `IlkernKernel` (see `_kernelkit.py`), a small
frozen descriptor produced by `make_kernel(...)` and executed through a uniform
envelope:

```text
make_kernel(name, category, stage, operations, input_types, output_types,
            description, metadata, executor)

kernel.run(payload, operation=...)  ->
{
  kernel, category, stage, operations, input_types, output_types,
  description, metadata, payload, options,
  result: { status, operation, value, diagnostics }
}
```

`_common.py` supplies the neutral JSON-shape helpers (`ensure_module`,
`ensure_function`, `ensure_block`, `ensure_instruction`, `walk_*`,
`dispatched`, `data_of`, `as_mapping`, `as_list`) so every kernel speaks the
same module dialect.  A module is a mapping with `functions`, `globals`,
`declarations`, and optional `regions` / `dialects`; a function carries
`blocks`, `locals`, and an `entry`; a block carries `instructions` and a
`terminator`; an instruction carries `op`, `operands`, and a `result`.

The kernel itself is a micro-program: it advertises a finite `operations` tuple,
maps each operation to a handler via `dispatched(...)`, and returns diagnostics
through a uniform `diagnostics` list rather than raising out of band.  This is
what makes kernels *composable*: any stage can consume the `value` of the
previous stage without caring about its internals.

`parse_kernel_argv` gives every kernel a CLI for free: `key=value` tokens,
`@file.json` payload injection, and inline `[...]`/`{...}` JSON.  This is the
seed of a `domainlet-exec`-style host surface without any C++.

## Current Kernel Surface

The `ilkern` layer now covers these DomIL strata:

- `core`: language-neutral module, function, block, region, instruction, type,
  value, unit, and dialect records.
- `frontend`: bridges from `fekern` into ILKERN for lexical streams, AST schema
  validation, semantic facts, rewrite normalization, and frontend diagnostics.
- `forms`: ANF and CPS projections for functional and interpreter-oriented
  lowering.
- `typed` and `ssa`: typed IR plus advanced SSA variants, including memory SSA
  and CSSA-style parallel copies.
- `graphs`: dominance, loop nests, and sea-of-nodes projections.
- `analysis`: alias/points-to, dataflow facts, taint flow, escape, and
  nullability.
- `rewrite`, `opt`, and `transform`: equality saturation, SCCP, value numbering,
  DCE, loop hoisting, and call threading.
- `dialects`: composition, conversion, verification, pattern rewriting, and
  dialect evolution.
- `lowering`: the HIR→MIR→LIR builder ladder plus bridges to `langsys` and
  `bekern` (frame, ABI, isel, regalloc, codegen, closures, exceptions).
- `profiles`: reusable projections that specialize one module shape into
  OOP, HIL/MIR/LIR, LLVM-like, MLIR-like, QBE-like, vtable, or compute-backend
  forms.
- `compute`: SIMT/compute lowering, launch geometry, memory spaces, resources,
  backend relay, and artifact planning.
- `backend`: architecture discovery, an instruction-selection suite, scheduling,
  layout/peepholes, and a lightweight performance profiler.
- `compose`: the `pipeline` micro-program that threads a module through an
  ordered list of advertised kernels.
- `verify`: `ir_verifier` for SSA properties, phi consistency, and reachability.

This suggests a multi-level DomIL design: HIR can preserve source structure and
semantic facts; MIR can normalize control, dataflow, and types; LIR can expose
machine-like operations, memory effects, calls, and target constraints; backend
profiles can then specialize LIR for object emission, compute kernels, or
interpreter bytecode.

## Projection Profiles

A distinctive ILKERN idea is the **profile as projection** rather than the
profile as a separate IR.  `profiles/` holds nine kernels that each *specialize*
the same neutral module into a recognizable shape without rebuilding it:

| Profile | Role |
| :--- | :--- |
| `hil_profile` | keep high-level constructs intact; source-shaped HIR |
| `mir_profile` | explicit temporaries and CFG blocks |
| `lir_profile` | machine-oriented register-like names |
| `llvm_profile` | typed functions + `define`-style text emission |
| `mlir_profile` | multi-region/dialect projection, add dialect, lower region |
| `qbe_profile` | small, simple backend projection + QBE text |
| `oop_profile` | class, vtable, and virtual-dispatch annotations |
| `vtable_profile` | vtable layout, method slots, virtual thunks |
| `compute_backend_profile` | SPIR-V / DirectX / AMDGPU / NVPTX backend selection |

The key contract is that projection is *derivable and reversible enough* to keep
a single source of truth: the neutral module is authoritative, and every profile
is a deterministic view over it.  This mirrors the multi-dialect philosophy in
`.agents/DOMIL.md` but keeps the IR *data* monomorphic, so a kernel pipeline can
be written once against the JSON shape and re-targeted by swapping profiles.

## Lowering Ladder

`lowering/` is where the neutral module actually *descends*.  The builders form
an explicit ladder, and each rung is a separate kernel so a host can stop at any
level (e.g. compile directly to bytecode from HIR, or lower all the way to LIR):

```text
ast_importer  ->  hir_builder  ->  mir_builder  ->  lir_builder
   (fekern AST)     (function HIR)   (temp+CFG MIR)   (register-named LIR)
      |                |                 |                 |
      |                +-- cfg_builder (langsys CFG)      |
      |                +-- ssa_builder / phi_builder      |
      |                +-- semantic_bridge (types, symbols, constraints)
      |                                                   |
      +-- closure_lowering (environment bundles, trampolines)
      +-- exception_builder (landing pads, unwind tables)
      +-- memory_model (alloca/load/store, scalar replacement)
```

The backend-facing rungs sit at the bottom, each a thin contract over `bekern`:

- `call_abi_builder` → `bekern.codegen.calling_convention`
- `backend_bridge` → `bekern` frame lowering / stack slots
- `isel_bridge` → `bekern.isel` pattern matching and legalization
- `regalloc_bridge` → `bekern.regalloc` live intervals, linear scan, coloring
- `codegen_bridge` → `bekern.codegen` assembly, binary, object emission

The ladder is deliberately *over-partitioned*: a future DomIL driver can compose
only the rungs it needs, and can insert dialect-lowering or optimization kernels
between rungs without disturbing the rest.

## Frontend Boundary

DomIL should accept frontend output only through explicit adapters.  The
frontend bridges make that boundary concrete:

- `ilkern.frontend.lexical_import` uses `fekern.parsing.lexer` to turn source
  text into deterministic token-stream metadata.
- `ilkern.frontend.ast_schema_import` wraps `fekern.ast.schema` so AST node
  shapes can seed an IL module only after schema validation.
- `ilkern.frontend.semantic_import` projects FE semantic kernels into symbol
  tables and normalized diagnostics.
- `ilkern.frontend.rewrite_import` imports FE rewrite rules as early AST or term
  normalizers before lowering.
- `ilkern.frontend.validation_import` lifts FE validation reports into the same
  diagnostic form consumed by IL verification.

The important rule is that DomIL should not infer a language from filenames or
incidental syntax.  A frontend gate must select a grammar, AST schema, semantic
contract, and rewrite policy deliberately.  That keeps multi-language support
composable instead of accidental.

## IR Contract

A DomIL module should remain JSON-shaped at the kernel boundary:

```text
module {
  dialects, declarations, globals, functions, regions, metadata
}

function {
  name, params, results, blocks, locals, effects, attributes
}

block {
  name, arguments, instructions, terminator, predecessors, successors
}

instruction {
  op, result, operands, type, effects, location, attributes
}
```

Individual profiles can tighten this shape.  HIR may allow source-level
constructs and unresolved dialect operations.  MIR should require explicit CFG
edges, typed values, and normalized effects.  LIR should make calls, frame
objects, memory spaces, and target operations explicit.  A compute profile can
add launch geometry, address spaces, subgroup operations, barriers, and resource
bindings.

The kernel *envelope* is part of the contract too: every `run()` returns
`result.value` (the IR payload) alongside a uniform `diagnostics` list and a
`status`.  Composition kernels (like `compose.pipeline`) consume `value` and
thread it forward, so a well-formed kernel can be dropped into any pipeline
position.

Verification should happen at every boundary.  The useful verifier checks are:
schema validity at import, block terminator consistency, predecessor/successor
agreement, SSA dominance, type agreement, effect legality, dialect availability,
and target feature legality.  `verify.ir_verifier` already covers SSA
properties, phi consistency, and reachability; the dialect-level counterpart is
`dialects.dialect_verifier`.

## SSA And Optimization

DomIL should use SSA as a normalization contract, not as the only representation.
The `ssa`, `graphs`, `analysis`, `opt`, and `transform` kernels should form the
middle-end pipeline:

1. Build CFG and dominance.
2. Insert phi nodes and memory SSA where useful.
3. Run sparse and graph-based analyses: liveness, reaching definitions,
   constants, alias/points-to, escape, nullability, taint, and effects.
4. Normalize with value numbering, SCCP, DCE, rewrite saturation, loop hoisting,
   and call threading.
5. Convert out of SSA or into CSSA when backend constraints need copies at edge
   boundaries.

`ssa.advanced_ssa` exposes `build_pruned_ssa`, `build_memory_ssa`,
`build_gated_ssa`, and `build_cssa` as separate operations, and `phi_builder`
keeps phi nodes independent (`insert_phi_nodes`, `prune_phis`,
`canonicalize_phis`, `lower_phi_to_copies`) so SSA permutations stay composable.
`graphs.sea_of_nodes` adds the value/control/memory edge view for scheduling and
backend passes.

The compiler optimization notes under `$DWHOME/.agents` emphasize SSA, register
allocation, scheduling, value numbering, DCE, and the interaction between
scheduling and allocation.  That matches the current `ilkern` split: middle-end
analyses should stay target independent, while scheduling, register constraints,
and call ABI decisions belong near the backend bridge.

## Dialects

DomIL should treat dialects as first-class contracts.  A dialect is not just an
operation namespace; it is a bundle of:

- operation names and operand/result constraints;
- type families and layout rules;
- verifier hooks;
- rewrite and canonicalization rules;
- lowering paths to other dialects;
- analysis interfaces, especially effects and memory behavior.

`ilkern.dialects` already provides composition, conversion, verification,
pattern rewriting, and evolution kernels.  `dialect_evolution` is worth calling
out: `version_dialect`, `upgrade_module`, `deprecate_operations`, and
`migrate_dialect` make dialects *time-versioned* contracts, so a module produced
under dialect v1 can be mechanically upgraded to v2 without a rewrite pass.

A practical implementation path is to define a minimal core dialect for
arithmetic, control, memory, calls, and metadata; then implement HIR, MIR, LIR,
compute, object, and interpreter dialects as extensions.  This mirrors
MLIR-style layering while staying inside DomWEAVE's domainlet discovery model.

## Backend And Architecture Boundary

Backend integration should be target-discovered.  `ilkern.backend.arch_bridge`
discovers concrete `bekern.arch` kernels at runtime and exposes four operations:

- `list_targets`: enumerate advertised backend architecture kernels.
- `describe_target`: return canonical target descriptors and available
  operation families.
- `route_arch_operation`: call a selected architecture kernel and preserve its
  diagnostic envelope.
- `plan_target_pipeline`: produce a target-specific ABI, SIMD/compute,
  encoding, and binary-format plan.

This is intentionally dynamic because `bekern/arch` is growing quickly:
AArch64/SVE/SME, AMD64 SIMD and encodings, BPF/BTF, DirectX, SPIR-V, NVPTX,
AMDGPU, LoongArch, M68K, MIPS, PPC, RISC-V, S390x, SPARC, TriCore, Wasm, and
BFD object helpers are all represented as small advertised kernels.  DomIL
should query these capabilities rather than hard-code a target matrix in the IL
layer.

The backend pipeline should look like this:

```text
typed MIR
  -> target feature selection
  -> ABI call/frame lowering
  -> instruction selection
  -> register allocation bridge
  -> scheduling and hazard handling
  -> peepholes/layout
  -> architecture encoding
  -> object/container emission
```

The `backend/` suite now names each of those steps as an operation:

- `isel_suite` wraps BURS (`select_burs`), DAG covering (`cover_dag`), a
  universal selector (`select_universal`), peepholes, superinstruction fusion
  (`fuse_superinstructions`), and a combined `select_pipeline`.
- `schedule_suite` wraps list scheduling, modulo scheduling, hazard detection,
  stall insertion, and schedule emission.
- `layout_peephole` wraps block placement, tail duplication, hot/cold splitting,
  branch folding, unreachable elimination, and machine CSE.
- `perf_profile` summarizes instruction mix, annotates hot paths, and estimates
  costs — a cheap, target-independent profiling signal before scheduling.

Compute targets use a parallel path:

```text
compute IR
  -> memory-space/resource binding
  -> launch geometry
  -> target compute lowering
  -> SPIR-V/NVPTX/AMDGPU/DXIL encoding or container emission
```

`compute/` splits this into `compute_ir` (normalize, address spaces, SIMT,
resource model, backend bridge), `launch_geometry` (dispatch, occupancy),
`memory_model` (spaces, barriers), `resource_bindings` (descriptor/register
spaces), `backend_relay` (SPIR-V/DirectX/AMDGPU/NVPTX dispatch), and
`artifact_bridge` (binary-format and object planning).

## Diagnostics And Verification

The uniform `diagnostics` list is the error contract.  A kernel signals failure
by returning `status: "error"` with one or more diagnostics carrying
`{severity, code, message, ...}` rather than raising (the executor catches
`IlkernInputError`, `KeyError`, `TypeError`, and `ValueError` and converts them
into the same shape).  This means a DomIL driver can aggregate diagnostics from
every stage of a pipeline and present a single, provenance-tagged report.

Verification is layered: `frontend.validation_import` lifts syntactic reports,
`verify.ir_verifier` checks structural SSA/CFG invariants,
`dialects.dialect_verifier` checks dialect contracts, and each backend bridge
preserves the originating kernel's diagnostic envelope.  A future `domilc`
driver should thread one shared diagnostic sink through all of these.

## Discovery And Bindlets

Every DomIL kernel should advertise deterministic metadata through `KERNEL` and
`ADVERTISEMENT` (each module exports `ADVERTISEMENT = KERNEL.advertisement` and
`get_advertisement()`).  The `IlkernKernel.advertisement` property derives a
stable descriptor with `capabilities.operations`, `operation_contracts`,
`input_types`/`output_types`, `resources`, `endpoints`, and `metadata`
(algorithm, complexity, invariants).  This satisfies the discovery contracts
documented in `$DWHOME/AGENTS.md` (`domainlet-watch`,
`domainlet-exec --advertise`).

The bindlet registry — `domainlet/bindlets/ilkern_bindlets.py`, not a top-level
`bindlets/` path — maps advertised kernels to host-facing bindlets via
`ILKERN_MODULES` and `get_ilkern_bindlet(...)`.  It should remain a thin
host-facing map over these kernels, not a separate semantic layer.  This keeps
Python domainlet kernels, C++ bindlets, discovery, and the generated
`MANIFEST.yaml` aligned.  (Regenerate manifests after adding kernels with
`scripts/generate_domainlet_manifests.py`.)

## Relationship To The DomIL System Spec

The `.agents/DOMIL.md` system is a C++ host (`domil`) that reaches `fekern`,
`langsys`, and `bekern` through bindlets.  `ilkern` is the *contract layer* that
makes that host thin:

- The C++ host should only ever see the neutral JSON module and the uniform
  kernel envelope; all IR semantics live behind kernel contracts.
- `.agents/DOMIL-EXTRA.md`'s textual directives (`.section`, `.struct`, data
  emission, visibility/linkage) map directly onto `core` records
  (`il_module`, `il_unit`, `il_type`, `il_value`, `il_dialect`) and
  `profiles` projections.
- The Lua `ldomil` metaprogramming surface and the C/Rust builder APIs are
  *host bindings over the same kernel contracts*, not parallel IR systems.

This keeps one source of truth: the kernel contract.  Hosts, textual syntax,
and bindlets are all projections of it.

## Implementation Plan

1. Define a small DomIL core profile using `ilkern.core`, `typed`, `ssa`, and
   `verify`.
2. Make frontend ingestion explicit: source -> `fekern` lexer/parser/AST/schema
   -> frontend import kernels -> HIR.
3. Add dialect manifests for HIR, MIR, LIR, compute, object, and interpreter
   profiles.
4. Build pipeline presets in `ilkern.compose.pipeline`: frontend import,
   normalization, typing, SSA, optimization, lowering, backend plan, emission.
5. Treat target data as discovered capabilities from `bekern.arch`, routed
   through `ilkern.backend.arch_bridge`.
6. Keep tests contract-driven: every new kernel should prove advertisement,
   payload shape, diagnostics, and at least one useful operation (the pattern in
   `tests/test_feature_kernels.py`).
7. Flesh out the lowering ladder rungs that are still stubs, and make each a
   verified kernel before wiring it into a preset.

## Ideation / Future Directions

The following are forward-looking kernels and design ideas that the current tree
does not yet cover, ranked roughly by leverage.  Each is stated as a *kernel
contract* so it can be added without disturbing the existing surface.

1. **Textual assembler kernel** (`ilkern.frontend.directive_import`).  A kernel
   that parses the `.agents/DOMIL-EXTRA.md` directive language into the neutral
   module.  This would give DomIL a *round-trip* textual form: source text ↔
   JSON module ↔ projected IR.  Pair it with a `directive_emit` kernel for
   pretty-printing modules back into `.section`/`.struct`/`.funcsig` form.

2. **Metaprogramming kernel** (`ilkern.metaprog.lua_bridge`).  Wrap the
   `third_party/lua` + `sol2` `ldomil` engine as a kernel that expands `.lua`
   blocks into emitted tokens before AST/type resolution, matching the phase
   order in `.agents/DOMIL-EXTRA.md`.

3. **Source-location and debug kernel** (`ilkern.meta.source_map`).  A
   provenance layer that tracks `.file`/`.line`/`.loc` metadata through every
   lowering rung so any projected IR or emitted object can carry a location
   back-pointer.  This is the glue for DWARF/PDB emission (`bekern` generator
   support) and for `domdbg`.

4. **Polyhedral kernel** (`ilkern.polyhedral`).  Wrap `langsys.polyhedral`
   (iteration domains, access relations, schedules, tiling, ISL/Polly bridges)
   as `ilkern` operations, so DomIL gets an affine loop-analysis stratum
   independent of any particular frontend.

5. **Concurrency kernel** (`ilkern.concurrency`).  Wrap `langsys.concurrency`
   (atomic normalization, barrier placement, happens-before, race detection,
   task graphs) so the middle end can reason about memory models before compute
   lowering hands barriers off to `compute.memory_model`.

6. **Interpreter/bytecode kernel** (`ilkern.interp`).  Wrap `langsys.interp`
   (bytecode encode/decode, stack/register VMs, dispatch, inline caches, OSR,
   deoptimization) so the *same* neutral module can be projected to an
   interpreted form — the natural complement to the OOP/vtable profiles.

7. **FFI kernel** (`ilkern.ffi`).  Wrap `langsys.ffi` (ABI lowering, call
   marshalling, callback bridges, variadic adapters) as the foreign-boundary
   contract that `call_abi_builder` currently sketches only for the direct-call
   case.

8. **Intrinsics and vectorization kernel** (`ilkern.intrinsics`).  Wrap
   `langsys.intrinsics` (lane packing, mask materialization, reduction lowering,
   shuffle canonicalization, vector lift) so the `backend` SIMD plans produced
   by `arch_bridge.plan_target_pipeline` have a matching middle-end producer.

9. **Runtime and GC kernel** (`ilkern.runtime`).  Wrap `langsys.runtime`
   (dynamic dispatch, GC write barriers, RTTI, stack unwinding) and
   `langsys.memory` (borrow/lifetime/region/sanitizer) so OOP and managed
   frontends get a runtime-stratum contract alongside the vtable profile.

10. **Extension-compilation kernel** (`ilkern.extcc`).  Wrap `langsys.extcc`
    (`xcg`, `xext`, `xpg`, `xphase`, `xsem`, `xst`, `xtr`, `xweave`) so
    user-defined passes, phases, and weavers are themselves discovered kernels —
    the ultimate realization of "micro-program" composition.

11. **Profile registry as discovery**.  Today profiles are a fixed `profiles/`
    package; a future step is to make each profile an *advertised kernel* so
    `compose.pipeline` can select "project to QBE" by discovery rather than by
    import path, exactly as `arch_bridge` discovers architectures.

12. **Persistent, hash-addressed modules**.  Integrate the `absyn_cache` LMDB
    layer (used elsewhere in DomWEAVE) to give every neutral module a content
    hash, enabling incremental recompilation, pipeline caching, and provenance
    tracking across restarts.

13. **A reference `domilc` driver**.  A thin host that consumes `compose.pipeline`
    presets, threads one diagnostic sink, and exposes `parse` / `lower` /
    `optimize` / `emit` subcommands — the C++ host in `.agents/DOMIL.md` becomes
    a bindlet shim over this driver rather than a reimplementation.

14. **Interpreter/REPL and LSP**.  With a round-trip textual form (1) and a
    provenance layer (3), DomIL can host an interactive REPL and an LSP server
    (`addons/`) that answer "lower this", "verify this", and "what dialect is
    this operation from" without a full compile.

The unifying principle for all of these is the one stated at the top: **define
stable contracts between small IR kernels, then let frontends and backends
attach to those contracts.**  Each future feature is not a new IR or a new
pass framework; it is one more advertised kernel that the existing pipeline can
thread.

## Research Notes

The CCIL, CCBE, and compiler-design MCP indexes were queried for IR, dialect,
SSA, lowering, and backend design material.  The configured local indexes did
not return matching facts, and web-backed CCBE lookups timed out in this
environment.  The `compiler-opt` MCP currently looks for its paper index under
`domainlet/.agents`; the available index is under `$DWHOME/.agents`, so the
report uses that local file directly for optimization context.
