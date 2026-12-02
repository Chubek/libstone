# Status and roadmap

Dynamo is a specification and an illustrative example corpus. This file is the
single place where completion state and open decisions are recorded; future
agents update it rather than scattering alternatives through the examples.

## Completion

| Area | State | Evidence |
| --- | --- | --- |
| Concept, vocabulary, two planes, four facets | Written | `01-architecture.md`, `GLOSSARY.md` |
| Facet catalogue | Written | `02-semantic-facets.md` |
| IR project specification (`Dynamo.toml`, ABI, facets, contracts) | Written; keys pinned as `dynamo.ir/v1` | `03-defining-an-ir.md`, `04-contracts.md` |
| Worked example projects | Written, illustrative | `examples/` |
| Pebble binding registry | Written | `interop/PEBBLE_BINDINGS.yaml` |
| Interoperability design | Written | `05-interoperability.md` |
| Verification and synthesis design | Written | `06-verification.md` |
| Mahak profile | Written, validated and plannable | `moonstone/mahak/suites/dynamo-ir.json`; `mahak validate` and `mahak plan` succeed |
| `dynamo init`, `dynamo-init.c` | Implemented | `driver/dynamo-init.c`, `driver/build.sh`, `driver/README.md`; 21 checks in `driver/tests/run.sh` pass |
| `ldynamo` host library | Planned | `01-architecture.md` |
| `Dynamo.toml` schema | Implemented, pinned `dynamo.ir/v1` | `driver/schema/dynamo-ir-v1.schema.json`; enforced by `dynamo check` |
| Data-plane contract validator | Implemented | `tools/validator/` (valijson); invoked by `dynamo check` |
| Driver verbs | `init`, `check` implemented; `build`, `facet`, `verify`, `bench`, `doc` planned | `03-defining-an-ir.md` §3.7; `driver/dynamo` |
| Generated IRs, builders, verifiers, documentation | Planned | `01-architecture.md` |
| CMake target | Not present by rule (standalone `driver/build.sh` and `tools/validator/build.sh` only) | — |
| Driver test suite | Written, passing | `driver/tests/run.sh` (21 checks) |
| Validation gates (`AGENTS.md` §8) | Implemented, passing | `tools/gates/dynamo-gates.sh` (12 checks: JSON tooling, YAML registries, Pebble paths, link check, conformance run) |
| Validator test suite | Written, passing | `tools/validator/tests/run-tests.sh` (14 checks) |

**Checks run in this revision:** `python3 -m json.tool` over the Mahak suite
and over `driver/schema/dynamo-ir-v1.schema.json`; `mahak validate` and
`mahak plan` on the suite; a JSON parse of the example contracts;
`driver/tests/run.sh` (21 checks: init, scaffold IPC, schema rejections,
`dynamo check` over every example); the data-plane validator
(`tools/validator`) run through `dynamo check` on every example. No Dynamo
IR has been built or executed, and no benchmark numbers have been collected.

Phase 2 exit condition status: `dynamo check` passes all six example
projects, with schema validation, referenced-file checks and the data-plane
contract validator (`tools/validator`) all live.

## Roadmap

| Phase | Deliverable | Exit condition |
| --- | --- | --- |
| 1 | Specification, glossary, facet catalogue, example corpus, Pebble bindings, Mahak profile | This revision. |
| 2 | `Dynamo.toml` schema, `dynamo init`, `dynamo-init.c`, contract validator on `valijson` | `dynamo check` validates every example project. |
| 3 | `ldynamo` host: CCAMR embedding, AST ingestion, facet dispatch, C11 ABI emission | One example builds a generated IR from its facet scripts. |
| 4 | Pebble adapters for analysis, rewrite, proof and synthesis | Each of the four facets runs against a real Pebble. |
| 5 | IR builders, verifiers, documentation generator, executed end-to-end test | A test builds, analyses, rewrites, verifies and documents one IR. |

## Open decisions

1. **TOML schema version.** **Resolved:** pinned as `dynamo.ir/v1`. The key
   set in `03-defining-an-ir.md` §3.2 is the contract, with one addition:
   the optional `[data_plane] homoiconic` key (a string path) already used
   by example 03. The pinned JSON Schema lives at
   `driver/schema/dynamo-ir-v1.schema.json` and is enforced by `dynamo check`.
2. **Facet ABI.** Whether facet scripts return a table (as in the examples) or
   register themselves through `ldynamo` callbacks.
3. **Contract schema URIs.** Whether `$id` values are URNs, repository-relative
   paths or URLs, and where versioned schemas are stored.
4. **Normalised control-plane model.** The shape of the internal representation
   that generators consume; Archon's ASIR is the precedent.
5. **Driver CLI.** **Resolved:** the §3.7 verb table is final for v1:
   `init`, `check`, `build`, `facet`, `verify`, `bench`, `doc`. `init` and
   `check` are implemented in `driver/`; the rest are planned and the driver
   reports them as not implemented rather than inventing behaviour.
6. **Adapter trust levels.** What evidence upgrades an `external` adapter to
   `checked`, and who records it.
7. **Measurement integration.** Which driver verbs emit `MAHAK-METRIC` records
   and how cost contracts are versioned.

Resolve one decision here, then update the affected examples, bindings and
documents in the same change. Do not let an example silently adopt a different
answer.
