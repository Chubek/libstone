# 1. Architecture

## 1.1 The two planes

Dynamo separates the control plane from the data plane.

The **control plane** is the IR and its semantics. It may be a linear
three-address code, a tree-shaped expression dialect, a graphical SSA, a stack
VM, a register VM, or a new profile defined in CCAMR Lua. It carries the shape
of the representation, the operations it admits and the meaning of each
operation. The control plane is written in CCAMR Lua scripts and declared in
`Dynamo.toml`; a C11 ABI header names the principal functions a generated IR
exposes.

The **data plane** is the set of contracts that drive what is done with the IR.
Contracts are JSON, YAML, CSV, S-expression or SQLite documents. They may carry
rewrite patterns, analysis algorithms, sources of truth, cost tables, proof
obligations, or requests to synthesise further data. Contracts are the binding
force between the IR and its end goal: they say which analysis to run, which
rewrite is legal, which proposition must be discharged and which candidate
programs are worth searching.

Separating the planes means the same control plane can be reused with a
different objective, and the same contract can be validated against several
control planes. Neither plane is allowed to smuggle host-language behaviour
into architectural semantics.

## 1.2 Four semantic facets

Every IR may be profiled along four facets. [02-semantic-facets.md](02-semantic-facets.md)
catalogues them; this section fixes their truth conditions.

| Facet | Produces | Truth condition | Principal Pebbles |
| --- | --- | --- | --- |
| Analysis | Facts about a program | Conservative approximation; an incomplete run is `unknown`, never a false fact | `wetstone`, `weighstone`, `novostone/Datalog`, `limestone/tunah` |
| Rewrite | A new representation | Equivalent or refining under stated preconditions, with preservation contracts | `blackstone`, `firestone/librewrite`, `firestone/libeqsat`, `novostone/QueryBasedIR` |
| Proof | An obligation and a verdict | `proved`, `disproved`, `unknown`, or `trusted assumption`; a timeout is `unknown` | `headstone/SMTLIB2`, `novostone/PCC`, `wetstone/verification` |
| Synthesis | A candidate program, rule, pass or domain | A candidate is checked against the specification before adoption | `headstone/SMTLIB2`, `moonstone/supersonic`, `novostone/ActionSemantics` |

A facet is not a pass. A pass is an algorithm with a schedule; a facet is a
named *view* of an IR's behaviour. Which algorithm implements a facet is chosen
by a profile, not hardcoded into the IR. This keeps instruction selection,
rewriting, analysis and synthesis strategies interchangeable.

## 1.3 Why CCAMR Lua is the ground zero

CCAMR serialises the AST of a Lua script, or parts of it, into S-expressions,
JSON, YAML or BSON. The sink may be a disk-resident file, a memory-mapped file
or a memory buffer. Three properties matter to Dynamo:

1. **Annotations and directives.** Constructs can be annotated, and directives
   may take parameters; global directives are carried through into the
   serialised AST. `{!Name#target:(params)}` directives and `meta` facilities
   make facet intentions explicit without executing them.
2. **Gradual typing.** The `typing` library registers new type terms with
   `typing.NewTerm`. CCAMR records these as semantic hints and does not judge
   them unless invoked. The hints are serialised with the AST, so a facet can
   read the intended typing discipline without imposing it on the host.
3. **Recoverable semantics.** Because the AST is data, Dynamo parses the
   serialisation, recovers the facet definitions and derives compiler metadata
   from them. The Lua source is the authoritative description; a derived
   analysis table is not a second source of truth.

The standalone `ldynamo` host links CCAMR and recovers supported declarations
directly from its parsed AST without evaluating Lua. It normalises linear
operation descriptors, indexes facet descriptors, and emits C11 metadata.
Execution through Pebble adapters is a later phase.

## 1.4 The IR lifecycle

```
Dynamo.toml + <ir>.h + CCAMR facet scripts + contracts
        |                         |
        |                         +--> JSON Schema validation (valijson)
        |                         +--> optional contract synthesis (SMTLIB2 / openaipp)
        v                         v
  CCAMR AST ingestion      --->  control-plane normalisation (ldynamo)
        |
        +--> facet descriptor lookup: analysis / rewrite / proof / synthesis
        |
        +--> C11 operation-descriptor header
        |
        +--> Pebble adapters (planned; interop/PEBBLE_BINDINGS.yaml)
        |
        +--> C11 operation builders and structural checks; Markdown reference
        |
        +--> opt-in measurement (moonstone/mahak, profile "dynamo")
```

The normalisation step is the equivalent of an architecture semantic IR for
intermediate representations: every generator consumes the normalised model
rather than inspecting the original syntax. Stable identifiers, explicit
feature predicates and versioned schemas keep generated artefacts reproducible.

## 1.5 Design principles

1. **Semantics first.** The facet profiles are authoritative; derived metadata
   follows from them.
2. **Describe once, generate many.** An IR is written once and consumed by
   analysis, rewrite, proof and synthesis facets.
3. **Bind, do not duplicate.** Capabilities that exist in a Pebble are reached
   through an adapter.
4. **Representation independence.** No mandatory dependency on LLVM IR,
   Firestone SSA or any single IR.
5. **Explicit truth.** Facts, equivalences, verdicts and candidates each carry
   their own conditions and limits.
6. **Opt-in measurement.** Benchmarking is a user request, not a build step.

## 1.6 What Dynamo is not

- It is not a new general-purpose programming language. Its specification
  language is CCAMR Lua plus TOML plus contracts.
- It is not an LLVM backend. It can describe IRs that lower into any host,
  including stack machines and SSA-based abstract machines.
- It is not a solver. It emits SMT-LIB2 obligations and consumes verdicts.
- It is not a benchmark. It has a Mahak profile that is used on request.

## 1.7 Relationship to the rest of libstone

Dynamo sits with the other Cornerstone generators. Where ASDL generates ASTs,
LLSynth generates language tools, Archon generates architecture databases and
Cephyr consumes Archon's machine IR, Dynamo generates *intermediate
representations and the reasoning attached to them*. The complete list of
Pebbles, their features and their completion state is the repository manifest
[PEBBLES.yaml](../../../PEBBLES.yaml); Dynamo's own bindings are in
[../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml).
