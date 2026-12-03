# Dynamo — a multi-level, dynamic IR toolkit

Dynamo is a Cornerstone generator for synthesising and generating intermediate
languages and intermediate representations. It takes a specification written in
CCAMR Lua and a set of data contracts, and it produces an IR together with the
analyses, rewrites, proof obligations and synthesis searches that follow from
that specification. It is designed to consume the rest of libstone rather than
to reimplement it: Firestone supplies IRs and rewriting engines, Wetstone and
Weighstone supply analyses, Novostone and SMTLIB2 supply proofs, and Mahak
supplies measurements.

> **Status:** the standalone driver supports `init`, `check`, `build`,
> `facet`, `verify`, `doc`, and opt-in `bench`. `ldynamo` generates a C11 header with operation
> descriptors and structural operation and program builders for linear CCAMR
> profiles, and a Markdown reference for linear, graphical, tree, stack-VM and
> register-VM profiles. `verify` checks typed SSA, compares acyclic SSA
> programs, evaluates project-defined structural invariants from a validated
> contract (including an explicitly enabled bounded pure Lua expression subset),
> and runs a proved rewrite pipeline (`rooted-dce`, `const-fold`,
> `copy-prop`, `const-prop`, `algebraic`, `cse`) that releases a candidate only
> after structural verification and a return-value proof.
> `loop-algebraic` separately rewrites identities in cyclic blocks using a
> checked structural certificate (`certified`), without an SMT verdict.
> The verifier also discharges
> explicit SMT-LIB2 obligations, executes stack- and register-VM programs under
> a budget (including control flow, fixed initialized cells and internal calls
> in both VM kinds), and lifts acyclic scalar register programs to verified SSA.
> Bounded [DRVM v1](docs/13-register-bytecode.md) and
> [DSVM v1](docs/14-stack-bytecode.md) toy bytecode readers feed the scalar
> register and stack checkers; the former also feeds the lifter. C++ hosts can
> also evaluate the integer SSA subset. See
> [docs/STATUS.md](docs/STATUS.md) for supported scope and limitations.

## The idea in one paragraph

Dynamo separates the **control plane** from the **data plane**. The control
plane is the IR: a linear three-address code, a tree dialect, a graphical SSA,
a stack VM, a register VM, or a custom profile defined in CCAMR Lua. The data
plane is a set of contracts — JSON, YAML, CSV, S-expression or SQLite documents
— that carry patterns, algorithms, sources of truth and synthesis requests.
Four **semantic facets** are profiled over every IR: **analysis**, **rewrite**,
**proof** and **synthesis**. A control plane without facets is a syntax; a
contract without a schema is a guess; Dynamo insists on both halves.

CCAMR is used because its AST can be serialised to S-expressions, JSON, YAML or
BSON, because `{!Name#target:(params)}` directives and global directives
survive that serialisation, and because `typing.NewTerm` carries semantic type
hints that are recorded without being judged. The serialised AST is the ground
zero from which Dynamo recovers the semantics of a facet.

## Canonical semantic model and facets (this revision)

Alongside the driver described above, this revision adds a **canonical semantic
model** layer. The two layers are additive and the existing verbs are unchanged
([docs/STATUS.md](docs/STATUS.md)). The new facet engines are exposed through the
header-only C++ library, a standalone CTest suite, the `wave` example, and an
additive `dynamo semantic <FILE.sem.json>` driver verb that reaches the canonical
model (W1). They are **compiled and executed** in this checkout (**57/57** CTest
targets pass on a fresh build). See [docs/FINAL_REPORT.md](docs/FINAL_REPORT.md)
for the full evidence-backed release report.

- `host/include/dynamo/semantic.hpp` is the frozen, authoritative,
  representation-independent `dynamo::sem::SemanticModel`
  (`dynamo.semantic-model/v1`, version 1.0.0). Every facet engine consumes it;
  there is no competing opcode catalogue.
- A new IR is a **public data declaration**, not a C++ change: `wave`
  (predicated dataflow) and `threeaddr` (linear) are declared in
  [examples/09-wave-dialect/](examples/09-wave-dialect/) with a typed lowering
  contract and pipeline. `Dynamo.toml` still pins `dynamo.ir/v1`.
- Eleven header-only C++20 facet engines (A01..A11) live in
  `host/include/dynamo/<mod>.hpp`, each in its own `dynamo::sem::aXX`
  namespace, with a standalone `host/tests/<mod>_test.cpp`. Verified lowering
  (`wave -> threeaddr`) is proof-grade via sound canonicalization with
  independently checkable, versioned certificates; bounded execution is
  evidence, never a universal proof.
- A12 registers these as standalone CTest targets through
  `host/cmake/dynamo_agents.cmake` (an explicit allowlist that avoids duplicate
  targets), records the Pebble/trust bindings in
  [interop/PEBBLE_BINDINGS.yaml](interop/PEBBLE_BINDINGS.yaml), mirrors decisions
  in [docs/DECISION_LOG.md](docs/DECISION_LOG.md) and tracks evidence-backed
  completeness in [docs/IMPLEMENTATION_MATRIX.md](docs/IMPLEMENTATION_MATRIX.md).

The full cross-engine `integration_demo.cpp` drives every facet over the `wave`
dialect and demonstrates the verified `wave -> threeaddr` lowering; it passes
39/39 checks. A second fix round (W1–W3) added the `dynamo semantic` verb, an
interchangeable proof solver hook with sound non-reflexive discharge,
verifier-gated synthesis, bidirectional lifting, canonical declaration ingest,
and a precise native-decoding scope doc. Post-merge verification: fresh CMake
build OK, **57/57 CTest targets pass** (51 + 5 new standalone + 1 CLI), all new
tests clean under ASan/UBSan, `dynamo check examples/09-wave-dialect` passes.
A sizable multi-part worked project lives in
[examples/10-forge-ir](examples/10-forge-ir/README.md),
[11-forge-facets](examples/11-forge-facets/README.md) and
[12-forge-lowering](examples/12-forge-lowering/README.md) (a 34-operation IR,
full facet/pipeline contracts and a verified three-level lowering stack, all
driven by public declarations — see [examples/README.md](examples/README.md)).
`dynamo.ir/v1`, all
existing public header signatures and every driver verb are preserved (ADR-005).
Benchmarking remains opt-in ([Benchmarking](#benchmarking)).

## What is in this directory

| Path | Contents |
| --- | --- |
| [AGENTS.md](AGENTS.md) | Working contract, vocabulary, layout and validation gates for future agents. |
| [docs/](docs/README.md) | Design, status, decision and completeness documents: architecture, facets, IR anatomy, contracts, interop, verification, benchmarking, status, decision log, implementation matrix, glossary. |
| [examples/](examples/README.md) | Worked IR projects, each with a `Dynamo.toml`, a C11 ABI header, CCAMR facet scripts, contracts and schemas. |
| [interop/](interop/README.md) | The Pebble binding registry and thin adapter sketches. |
| [bench/](bench/README.md) | How to reach the `dynamo` Mahak profile; benchmarking is opt-in. |
| `../../PEBBLES.yaml` | Repository-wide manifest of all Pebbles, grouped by creed. |

## A first look

The smallest example is [examples/01-linear-3ac/](examples/01-linear-3ac/): a
linear three-address IR with constant propagation, an add-zero rewrite,
proof and synthesis requests, schema-validated contracts and a C11 ABI declaration. Its
`README.md` says which parts are illustrative and which Pebbles it binds to.

```
examples/01-linear-3ac/
├── Dynamo.toml
├── threeaddr.h
├── facets/                 IR and facet declarations in CCAMR Lua
└── contracts/              data-plane documents and schemas
```

The planned workflow, described in [docs/03-defining-an-ir.md](docs/03-defining-an-ir.md),
is: initialise `Dynamo.toml`, declare the C11 ABI, choose the IR kind, write the
facet profiles, write and validate the contracts, bind the Pebbles, document the
example.

## Relations to other Pebbles

[interop/PEBBLE_BINDINGS.yaml](interop/PEBBLE_BINDINGS.yaml) is the
machine-readable registry. In prose:

- **Control plane**: `headstone/CCAMR`, `firestone`, `flintstone`,
  `cornerstone/Archon`.
- **Analysis facet**: `wetstone`, `weighstone`, `novostone/Datalog` + `CCDB`,
  `limestone/tunah`.
- **Rewrite facet**: `blackstone`, `firestone/librewrite` + `libeqsat`,
  `novostone/QueryBasedIR`, `limestone/metacode`.
- **Proof facet**: `headstone/SMTLIB2`, `novostone/PCC`,
  `wetstone/verification`, `third_party/satie`.
- **Synthesis facet**: `headstone/SMTLIB2`, `moonstone/supersonic`,
  `novostone/ActionSemantics`, `third_party/openaipp`.
- **Binary and object tooling**: `sandstone`, `yellowstone`, `limestone/bin2bin`.
- **Binding and validation**: `tourchstone/xbind`, `third_party/valijson`,
  `third_party/S7`, `third_party/sfsexp`, `third_party/tomlc99`.
- **Measurement** (opt-in): `moonstone/mahak`, `moonstone/prolific`.

## Benchmarking

`moonstone/mahak/suites/dynamo-ir.json` is a Mahak suite profile for measuring
IR construction and facet execution. It is used **only when a user asks for
measurements**; nothing in Dynamo enables it by default. See
[docs/07-benchmarking.md](docs/07-benchmarking.md).

## Building

Build and test the standalone host as described in the
[driver README](driver/README.md). With `build_dir` pointing at that build
directory, run this from `cornerstone/Dynamo/`:

```sh
"$build_dir/dynamo" build --output-dir "$build_dir/generated" examples/01-linear-3ac
"$build_dir/dynamo" facet analysis examples/01-linear-3ac
"$build_dir/dynamo" doc --output-dir "$build_dir/generated" examples/01-linear-3ac
```
