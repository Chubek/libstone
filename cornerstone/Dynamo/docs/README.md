# Dynamo documentation

These are preliminary design documents. They specify Dynamo; they do not
describe a working implementation. Every planned command, schema and API is
marked as such, and the state of each part is recorded in [STATUS.md](STATUS.md).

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
| — | [STATUS.md](STATUS.md) | What exists, what is planned, what is open? |
| — | [GLOSSARY.md](GLOSSARY.md) | What do the shared terms mean? |

For the agent-facing rules, start at [../AGENTS.md](../AGENTS.md). For the
worked projects, start at [../examples/README.md](../examples/README.md). For
the machine-readable Pebble registry, see
[../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml) and the
repository-wide [PEBBLES.yaml](../../../PEBBLES.yaml).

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
| Example projects | Written, illustrative. |
| Pebble bindings | Written as a registry and adapter sketches. |
| Mahak profile | Written and validated with `mahak validate`. |
| Driver, TOML schema, `ldynamo`, generated IRs | Planned. |
