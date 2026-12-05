# Dynamo documentation

These documents describe the design and the currently supported subset.
See [STATUS.md](STATUS.md) for what the standalone driver and host implement
and what remains planned.

## Reading order

| # | Document | Question it answers |
| --- | --- | --- |
| 1 | [01-architecture.md](01-architecture.md) | What are the two planes, the four facets and the IR lifecycle? |
| 2 | [02-semantic-facets.md](02-semantic-facets.md) | What does each facet profile cover? |
| 3 | [03-defining-an-ir.md](03-defining-an-ir.md) | What files make up a Dynamo IR project? |
| 4 | [04-contracts.md](04-contracts.md) | How is the data plane written, validated and generated? |
| 5 | [05-interoperability.md](05-interoperability.md) | How does Dynamo bind to the other Pebbles? |
| 6 | [06-verification.md](06-verification.md) | How do proof and synthesis use SMT-LIB2 and PCC? |
| 7 | [07-benchmarking.md](07-benchmarking.md) | How is the Mahak profile used, and when? |
| 8 | [08-ssa-programs.md](08-ssa-programs.md) | How does Dynamo verify a concrete typed SSA program? |
| 9 | [09-stack-vm-programs.md](09-stack-vm-programs.md) | How does Dynamo verify and execute a stack-VM program? |
| 10 | [10-register-vm-programs.md](10-register-vm-programs.md) | How does Dynamo verify and execute a register-VM program? |
| 11 | [11-binary-lifting.md](11-binary-lifting.md) | How does Dynamo lift a bounded decoded register program to SSA, and what is checked? |
| 12 | [12-project-invariants.md](12-project-invariants.md) | How are project-defined predicates checked against verified SSA? |
| 13 | [13-register-bytecode.md](13-register-bytecode.md) | How does bounded toy bytecode feed the existing register verifier and lifter? |
| 14 | [14-stack-bytecode.md](14-stack-bytecode.md) | How does bounded toy bytecode feed the existing stack verifier? |
| 16 | [16-binary-lifting-and-lowering-scope.md](16-binary-lifting-and-lowering-scope.md) | What is the honest scope of lifting and lowering? |
| 17 | [17-bitvector-semantics.md](17-bitvector-semantics.md) | **Normative** bit-vector and execution semantics, with exhaustive tables. |
| 18 | [18-execution-contract.md](18-execution-contract.md) | The execution contract: Parallel, undefinedness, traps, budget. |
| 19 | [19-corrective-round.md](19-corrective-round.md) | What this corrective round fixed, and the evidence for it. |
| — | [Dynamo embedding C ABI v1](20-embedding-c-abi.md) | How can a C host build and inspect a model and verify SSA structure? |
| — | [Mahak benchmark evidence](20-benchmark-evidence.md) | What did the opt-in stack-VM measurement exercise? |
| 21 | [21-strict-project-schedules.md](21-strict-project-schedules.md) | How does a user-authored strict schedule run through the public driver, and what does replay re-check? |
| 22 | [22-certificate-bundles.md](22-certificate-bundles.md) | How is a multi-artifact certificate bundle exported, replayed offline, invalidated and classified? |
| 23 | [23-randomized-testing.md](23-randomized-testing.md) | How is the evaluator cross-checked by seeded randomized differentials, and what is sampled versus exhaustive? |
| 24 | [24-facet-callbacks.md](24-facet-callbacks.md) | How do projects declare and invoke bounded, typed CCAMR facet callbacks? |
| — | [SSA synthesis](ssa-synthesis.md) | How are candidate replacements discovered, verified, and reinserted into typed SSA? |
| 24 | [24-facet-callbacks.md](24-facet-callbacks.md) | How do hosts discover and invoke a bounded typed CCAMR facet callback? |
| — | [BASELINE_EVIDENCE.md](BASELINE_EVIDENCE.md) | What is the measured baseline suite, on which toolchain, with which skips? |
| — | [RELEASE_EVIDENCE.md](RELEASE_EVIDENCE.md) | What was proved, sampled or deferred at a given revision and platform? |
| — | [DECISION_LOG.md](DECISION_LOG.md) | Which architectural decisions were accepted, when, and why? |
| — | [IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md) | Which capability is demonstrated, documented or open? |
| — | [STATUS.md](STATUS.md) | What exists, what is planned, what is open? |
| — | [GLOSSARY.md](GLOSSARY.md) | What do the shared terms mean? |

For the agent-facing rules, start at `../AGENTS.md`, which is a **local working
file**: it is listed in `.gitignore` and is therefore not part of the committed
tree, so a fresh clone will not contain it. For the
worked projects, start at [../examples/README.md](../examples/README.md). For
the machine-readable Pebble registry, see
[../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml) and the
repository-wide [MANIFEST.yaml](../../../MANIFEST.yaml).

## Conventions used here

- **Planned** — an interface that is specified but not implemented.
- **Illustrative** — a file that shows the intended shape and has not been run.
- **Pebble** — a top-level libstone subsystem, as defined in the root README.
- `CCAMR Lua`, `SMT-LIB2`, `Dynamo.toml`, `ldynamo` and `dynamo init` are the
  spellings used across the entire corpus.

## Status at a glance

| Area | State |
| --- | --- |
| Concept, vocabulary, facet catalogue | Written here. |
| Example projects | `01-linear-3ac` exercises all four adapters; individual example READMEs distinguish working components from illustrative declarations. |
| Pebble bindings | Written as a registry and adapter sketches. |
| Mahak profile | Re-validated at revision `4928da1e`: `mahak validate moonstone/mahak/suites/dynamo-ir.json` → `ok (1 targets, 4 benchmarks)`. The suite file must be present; see [STATUS.md](STATUS.md#prerequisites-and-what-degrades-without-them). |
| Driver, TOML schema, `ldynamo`, generation | Standalone implementation with nine verbs (`init`, `check`, `semantic`, `execute`, `build`, `doc`, `facet`, `verify`, `bench`); see [STATUS.md](STATUS.md) for its limits and prerequisites. |

Prerequisites and their failure modes are tabulated once, in
[STATUS.md](STATUS.md#prerequisites-and-what-degrades-without-them). They are
not repeated here, so this page cannot drift from that table.
