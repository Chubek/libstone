# 5. Interoperability with the other Pebbles

Dynamo is a composition layer. It binds to existing libstone Pebbles through
adapters and never duplicates their algorithms. The machine-readable registry
is [../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml); this
chapter explains the shape of a binding and the reasoning behind it.

The repository-wide [MANIFEST.yaml](../../../MANIFEST.yaml) records subsystem
features, examples, completion state and tags. Dynamo's
own principle is *specification-first*: describe once, generate many. Bindings are
how that description reaches the rest of libstone.

## 5.1 What a binding is

A binding has five fields:

| Field | Meaning |
| --- | --- |
| `pebble` | Root-relative path of the Pebble or sub-Pebble. |
| `facet` | Which semantic facet consumes it (`analysis`, `rewrite`, `proof`, `synthesis`, or `control_plane`). |
| `adapter` | The thin translation layer between Dynamo contracts and the Pebble's API. |
| `contract` | The schema that governs the exchanged data. |
| `trust` | `verified`, `checked`, or `external`. An `external` adapter cannot make an affected proof report `proved`. |

An adapter translates data. It does not implement an analysis, a solver, a
scheduler or a register allocator that already exists in the Pebble.

## 5.2 The binding map

| Pebble | Facet | What Dynamo takes from it | Adapter / contract |
| --- | --- | --- | --- |
| `headstone/CCAMR` | `control_plane` | Lua profiles, `{!…}` directives, `typing.NewTerm`, multi-format AST serialisation, `meta`/`ppx` | `interop/adapters/ccamr-ast.lua` · `dynamo.ast.v1` |
| `headstone/SMTLIB2` | `proof`, `synthesis` | **Proof:** bounded SMT-LIB2 obligation discharge — negated-goal `unsat` → `proved`, `sat` → `disproved` (with counterexample), timeout/unsupported → `unknown` (never `proved`); declared assumptions → `trusted assumption`. **Synthesis:** bounded CEGIS-style enumeration over the instruction grammar, each candidate checked with `(assert (not (= source candidate)))` through a real `smtlib2::Session`; the candidate is returned with its own `verification` verdict and is never adopted | `host/src/adapters/proof.cpp` · `dynamo.obligation.v1`; `host/src/adapters/synthesis.cpp` · `dynamo.contract.grammar.v1` |
| `firestone` | `control_plane`, `rewrite`, `analysis` | `libir/SimpleSSAGraph` verifies concrete typed SSA programs; other IR graphs, rewrite and backend facilities remain integration candidates. | `host/src/ssa_verify.cpp` · `dynamo.ssa-program.v1`; `interop/adapters/firestone-ir.lua` · `dynamo.ir.v1` |
| `blackstone` | `rewrite` | 191 Lua optimisation kernels (`lrewrite`) with declared `requires`/`preserves`, run over a single-block SSA lift of the linear program through the `blackstone.h` C API; an unmatched or no-op rule reports `rejected` with no fabricated output. The kernel directory is taken from the contract `kernels` field, `DYNAMO_BLACKSTONE_KERNEL_DIR`, or the compile definition; a relative value such as `blackstone/kernels` resolves against the working directory and its ancestors, so the example runs from the repository root with no environment variable | `host/src/adapters/rewrite.cpp` · `dynamo.contract.rewrite.v1` |
| `flintstone` | `control_plane`, `rewrite` | Parametric dialects, verified lowering, C ABI, SDK | `interop/adapters/flintstone-dialect.lua` · `dynamo.dialect.v1` |
| `limestone` | `analysis`, `rewrite`, `control_plane` | Machine IR, metatracing, binary translation, equality saturation, scheduling | `interop/adapters/limestone-mir.lua` · `dynamo.mir.v1` |
| `wetstone` | `analysis` | Sparse forward constant propagation (`wetstone::df::sccp`) over the normalised linear control plane | `host/src/adapters/analysis.cpp` · `dynamo.facts.v1` |
| `weighstone` | `analysis` | Exact integer, interval, congruence, polyhedral and dependence reasoning | `interop/adapters/weighstone-facts.lua` · `dynamo.facts.v1` |
| `novostone` | `analysis`, `rewrite`, `proof` | Datalog/CCDB relational analysis, query-based rewrites, speculative IR, cost models, PCC, ActionSemantics | `interop/adapters/novostone-pcc.lua` · `dynamo.certificate.v1` |
| `moonstone` | `control_plane`, `synthesis`, measurement | ExoML contract extraction, Supersonic synthesis, Prolific profiling, Mahak benchmarking | `interop/adapters/mahak-cost.lua` · `dynamo.cost.v1` |
| `sandstone` | `analysis`, `synthesis` | SymAS/DSymspec/ArchML encodings, assembler, decoder, instruction-selection data | `interop/adapters/sandstone-encoding.lua` · `dynamo.encoding.v1` |
| `sandstone/objchain` | `analysis` | ELF section, symbol, relocation and load-segment inspection used by the native x86-64 lifter | `host/src/native_x86_64.cpp`; `interop/adapters/objchain-object.lua` (illustrative) · `dynamo.object.v1` |
| `tourchstone` | `control_plane` | XBind generated bindings for the C11 ABI header, dynamic loading, foreign calls | `interop/adapters/xbind-abi.lua` · `dynamo.abi.v1` |
| `cornerstone/Archon` | `control_plane`, `proof` | Architecture descriptions, ASIR, capability matrices, equivalence and conformance properties | `interop/adapters/archon-asir.lua` · `dynamo.isa.v1` |
| `cornerstone/ASDL` | `control_plane` | Generated C11 ASTs, visitors and runtimes for tree-shaped IRs | `interop/adapters/asdl-ast.lua` · `dynamo.ast.v1` |
| `cornerstone/LLSynth` | `synthesis` | Language-tool and interpreter synthesis | `interop/adapters/llsynth-tool.lua` · `dynamo.tool.v1` |
| `cornerstone/Aurocks` | `control_plane` | Scannerless parsers and grammar frontends for facet DSLs | `interop/adapters/aurocks-parser.lua` · `dynamo.grammar.v1` |
| `mortarstone/Cephyr` | `control_plane`, measurement | A C11 compiler built on Archon MIR; a worked consumer of generated IR | `interop/adapters/cephyr-mir.lua` · `dynamo.mir.v1` |
| `cornerstone/Amalgam8` | `control_plane` | Staged DSL emission of header-only C11 APIs | `interop/adapters/amalgam8-emit.lua` · `dynamo.abi.v1` |
| `quoinstone/MetaVect` | `control_plane` | A verified intermediate representation with two backends | `interop/adapters/metavect-ir.lua` · `dynamo.ir.v1` |
| `cornerstone/ArchVirt` | `analysis` | Machine profiles and virtual hardware for binary and ISA-level analysis | `interop/adapters/archvirt-machine.lua` · `dynamo.isa.v1` |
| `third_party/valijson` | `control_plane` | JSON Schema validation of all contracts | `interop/adapters/valijson-schema.lua` · `dynamo.schema.v1` |
| `third_party/openaipp` | `synthesis` | LLM-proposed contracts, always validated before adoption | `interop/adapters/openaipp-contract.lua` · `dynamo.contract.v1` |
| `third_party/S7`, `sfsexp` | `control_plane` | Homoiconic contract data and S-expression reading | `interop/adapters/s7-homoiconic.lua` · `dynamo.sexp.v1` |
| `third_party/tomlc99` | `control_plane` | `Dynamo.toml` parsing | `interop/adapters/toml-init.lua` · `dynamo.project.v1` |

## 5.3 Examples of composed workflows

**Analysis over a linear IR.** A `linear` control plane is normalised into a
Firestone `ControlFlowGraph`; a Wetstone worklist solver produces facts; the
facts are written as a `dynamo.facts.v1` contract. The facet script never
reimplements liveness. See
[../examples/01-linear-3ac/](../examples/01-linear-3ac/).

**Rewrite with a proof.** A Blackstone kernel proposes a rewrite with its
`requires`/`preserves` contract; SMTLIB2 discharges the equivalence obligation;
`novostone/PCC` packages the artifact as proof-carrying output. See
[../examples/02-graphical-ssa/](../examples/02-graphical-ssa/).

The rewrite adapter itself is exercised end to end by
`dynamo facet rewrite --run --contract
examples/01-linear-3ac/contracts/rewrites.json examples/01-linear-3ac` from the
repository root. That contract names `"kernels": "blackstone/kernels"`; the
adapter resolves the relative path against the working directory and its
ancestors, so no environment variable or absolute machine path is required. The
`add`-zero program is rewritten by Blackstone's `add_zero` kernel to `copy`,
reporting `status: applied`, `changed: true`.

**Binary lifting.** Objchain inspects ELF for Dynamo's restricted
[native x86-64 lifter](11-binary-lifting.md#linux-x86-64-sysv-object-round-trip-c).
The [register-VM example](../examples/04-register-vm-lifting/) illustrates
combining object and encoding facts with symbolic execution and binary
translation.

**Synthesis with a cost profile.** SMTLIB2 bounds the search; `weighstone`
checks arithmetic side conditions; a Mahak measurement session supplies the
cost data used by the extraction objective — only when the user asked for
measurement. See [../examples/06-smt-superopt/](../examples/06-smt-superopt/).

**Bounded register memory and calls.** Fixed cells lower to integer fields of
a typed Firestone `Environment` object. Internal `Call`/`Return` instructions
use Firestone activations and runtime limits, while the adapter counts source
instructions across all frames. See
[example 07](../examples/07-register-memory-calls/README.md) and the
[execution contract](10-register-vm-programs.md#fixed-cells-and-internal-calls).

## 5.4 Adding a binding

1. Confirm the capability exists in the Pebble; read its README and any
   `STATUS.md` before referencing it.
2. Choose the facet and the contract schema. Reuse an existing schema when the
   data has the same shape.
3. Add one row to `interop/PEBBLE_BINDINGS.yaml` with all five fields.
4. Add a thin adapter sketch under `interop/adapters/` if no adapter covers the
   Pebble's API shape.
5. Reference the binding from the example that uses it, and from the
   Pebble-by-Pebble table above.
6. Keep the `trust` field honest: an opaque external hook is `external`.

## 5.5 Boundaries

- Dynamo does not modify a Pebble's public API. If a Pebble lacks a needed
  surface, the gap is recorded in [STATUS.md](STATUS.md), not patched around
  with a private fork.
- Dynamo does not add a new top-level Pebble.
- Bindings name paths that exist in this checkout; broken paths are a
  validation failure (see [../AGENTS.md](../AGENTS.md), §8).
- Measurement remains opt-in; `moonstone/mahak` is reached only through
  [07-benchmarking.md](07-benchmarking.md).
