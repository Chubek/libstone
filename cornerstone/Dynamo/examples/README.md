# Dynamo examples

Each project has a `Dynamo.toml`, a C11 ABI header, CCAMR Lua facet scripts,
schema-governed contracts and a README that says which Pebbles it binds to.

> **Status:** the standalone driver generates a C11 header and a reference
> document for `01-linear-3ac`. CTest `dynamo.e2e` exercises the four adapters
> against that project, `dynamo.vm-cli` verifies and executes the integer
> program in `03-stack-vm`, and `dynamo.stack-memory-calls` runs the extended
> program in `08-stack-memory-calls`. Lua callbacks remain illustrative. Every JSON contract is checked with
> `dynamo-validate` ([../tools/validator/README.md](../tools/validator/README.md))
> and every YAML/CSV contract against its schema from its canonical JSON view
> ([../tools/gates/dynamo-gates.sh](../tools/gates/dynamo-gates.sh)).
> Validation is a document check only; it does not execute the examples.

| # | Project | IR kind | Facets | Teaches |
| --- | --- | --- | --- | --- |
| 01 | [01-linear-3ac](01-linear-3ac/README.md) | `linear` | analysis, rewrite, proof, synthesis | The two planes in their smallest form; constant propagation, add-zero rewriting, obligation discharge and bounded synthesis. |
| 02 | [02-graphical-ssa](02-graphical-ssa/README.md) | `graphical` | rewrite, proof | A rewrite gated by an SMT-LIB2 obligation and a proof-carrying certificate. |
| 03 | [03-stack-vm](03-stack-vm/README.md) | `stack_vm` | analysis | Stack-VM declaration, verification and execution; illustrative homoiconic contracts. |
| 04 | [04-register-vm-lifting](04-register-vm-lifting/README.md) | `register_vm` | analysis | Decoded register-program execution, bounded acyclic SSA lifting and illustrative object contracts. |
| 05 | [05-tree-dialect-interop](05-tree-dialect-interop/README.md) | `tree` | analysis, rewrite | Tree declaration inspection and illustrative equality-saturation and analysis facets. |
| 06 | [06-smt-superopt](06-smt-superopt/README.md) | `linear` | proof, synthesis | Bounded CEGIS search with equivalence obligations and a cost objective. |
| 07 | [07-register-memory-calls](07-register-memory-calls/README.md) | `register_vm` | — | Fixed initialized i64 cells, internal calls and recursion with bounded execution. |
| 08 | [08-stack-memory-calls](08-stack-memory-calls/README.md) | `stack_vm` | — | Fixed initialized i32 cells, internal calls and recursion with private operand stacks. |

## The common skeleton

```
<NN>-<name>/
├── Dynamo.toml                 project declaration (dynamo.ir/v1 schema)
├── <name>.h                    C11 ABI declaration, no implementation
├── facets/
│   ├── ir.<name>.lua           control plane
│   └── <facet>.<name>.lua      one file per enabled facet
├── contracts/
│   ├── *.schema.json           JSON Schemas
│   └── *                       JSON / YAML / CSV / S-expression / Scheme data
└── README.md                   purpose, Pebbles, limits, planned workflow
```

`[benchmark] enabled` is `false` in every project. Benchmarking is opt-in and
is described in [../docs/07-benchmarking.md](../docs/07-benchmarking.md).

## Reading order

Start with 01, then 02 for the proof gate, 03 for non-register machines, 04 for
binary tooling, 05 for interop, and 06 for synthesis. Examples 07 and 08 show
the bounded memory/call extensions of the register and stack VMs. Each README
lists the Pebbles it binds to; the authoritative registry is
[../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml).

## Adding an example

1. Copy the skeleton and keep the naming rules in
   [../AGENTS.md](../AGENTS.md), §2.
2. Choose an IR kind not already covered, or a facet composition not already
   shown. An example that repeats an earlier one should say what it adds.
3. Give every contract a schema, and label every file **illustrative**.
4. Add a row to the table above and to
   [../docs/05-interoperability.md](../docs/05-interoperability.md) for any new
   binding.
5. Do not enable benchmarking by default.
