# Dynamo ↔ Pebble interoperability

Dynamo is a composition layer. It binds to the existing libstone Pebbles; it
does not reimplement their algorithms. This directory is the contract for those
bindings.

> **Status:** the Lua adapters in this directory are illustrative sketches, not
> executable bindings. The registry also lists host adapters and documented-only
> precedents; see each row and the host documentation for its actual status.

## Files

| Path | Role |
| --- | --- |
| `PEBBLE_BINDINGS.yaml` | Machine-readable registry of Pebble bindings and documented precedents. |
| `adapters/` | Thin illustrative bridge sketches, one per named adapter in the registry. |
| `schemas/` | JSON Schemas for the offline SSA synthesis proposal and cost protocols. |
| `tests/` | Isolated sketch and schema smoke tests; these do not test a live integration. |

## The binding contract

Rows have at least these fields (some contain additional metadata):

```yaml
- pebble: wetstone/dataflow-analysis
  facet: analysis
  adapter: interop/adapters/wetstone-analysis.lua
  contract: dynamo.facts.v1
  trust: checked
  usage: "Run a forward worklist solver over a normalised control plane"
  example: examples/01-linear-3ac
```

| Field | Meaning |
| --- | --- |
| `pebble` | Root-relative path that exists in this checkout. |
| `facet` | The consuming facet, such as `control_plane`, `analysis`, `rewrite`, `proof` or `synthesis`. |
| `adapter` | Dynamo-relative path of the host implementation or illustrative sketch. |
| `contract` | Contract or protocol name for the exchanged data. |
| `trust` | `verified`, `checked` or `external`. An `external` adapter cannot make an affected proof report `proved`. |
| `usage` | One line describing what Dynamo takes from the Pebble. |
| `example` | The example project that demonstrates the binding. |

## Rules for adding a binding

1. Read the Pebble's README, `STATUS.md` or capability matrix before naming a
   capability. Do not claim a facility the Pebble does not document.
2. Choose the facet and reuse an existing contract schema when the data has the
   same shape. A new schema needs a `$id` and a version.
3. Add one row to `PEBBLE_BINDINGS.yaml` and one sketch under `adapters/` if no
   existing sketch covers the Pebble's API shape.
4. Reference the binding from [../docs/05-interoperability.md](../docs/05-interoperability.md)
   and from an example README.
5. Keep `trust` honest. An opaque external hook is `external`.
6. Verify that the `pebble` path and `adapter` path both exist; broken paths are
   a validation failure (see [../AGENTS.md](../AGENTS.md), §8).

## What an adapter is allowed to do

An adapter translates between a Dynamo contract and a Pebble's API: it
ingests a validated contract, dispatches to the Pebble, and emits a result
contract. It may normalise names and shapes. It may not implement an analysis,
a solver, a scheduler, a register allocator or a rewrite engine that already
exists in the Pebble, and it may not silently upgrade `unknown` to a fact or a
verdict.

## Smoke tests

From `cornerstone/Dynamo`, run:

```sh
lua interop/tests/adapters.lua interop/adapters/*.lua
python3 interop/tests/schemas.py
```

The Lua test strips CCAMR directives before loading the sketches; it checks
only their placeholder behavior. The schema test requires Python's
`fastjsonschema` package. Schema validation is not a replacement for the host
parser's byte and nesting limits, SSA verification, or proof checks.

## Trust and truth

| Trust level | Meaning |
| --- | --- |
| `verified` | The binding's own transformation has a discharged proof obligation. |
| `checked` | The binding is schema-validated and its result is checked before adoption. |
| `external` | An opaque host, model or native hook; affected proofs cannot report `proved` without a modelled contract. |

Benchmarking bindings (`moonstone/mahak`, `moonstone/prolific`) are opt-in: no
example enables measurement by default. See
[../docs/07-benchmarking.md](../docs/07-benchmarking.md).

## Repository-wide view

For every Pebble's features, usages, examples, completion assessment and
**principle** tag, see [../../../MANIFEST.yaml](../../../MANIFEST.yaml).
