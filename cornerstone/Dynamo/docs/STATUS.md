# Status and roadmap

Dynamo is a specification and an illustrative example corpus. This file is the
single place where completion state and open decisions are recorded; future
agents update it rather than scattering alternatives through the examples.

## Completion

| Area | State | Evidence |
| --- | --- | --- |
| Concept, vocabulary, two planes, four facets | Written | `01-architecture.md`, `GLOSSARY.md` |
| Facet catalogue | Written | `02-semantic-facets.md` |
| IR project specification (`Dynamo.toml`, ABI, facets, contracts) | Written, planned | `03-defining-an-ir.md`, `04-contracts.md` |
| Worked example projects | Written, illustrative | `examples/` |
| Pebble binding registry | Written | `interop/PEBBLE_BINDINGS.yaml` |
| Interoperability design | Written | `05-interoperability.md` |
| Verification and synthesis design | Written | `06-verification.md` |
| Mahak profile | Written, validated and plannable | `moonstone/mahak/suites/dynamo-ir.json`; `mahak validate` and `mahak plan` succeed |
| `dynamo init`, `dynamo-init.c` | Planned | `03-defining-an-ir.md` |
| `ldynamo` host library | Planned | `01-architecture.md` |
| `Dynamo.toml` schema and validator | Planned | `03-defining-an-ir.md` |
| Driver verbs (`build`, `check`, `facet`, `verify`, `doc`, `bench`) | Planned | `03-defining-an-ir.md` |
| Generated IRs, builders, verifiers, documentation | Planned | `01-architecture.md` |
| CMake target and test suite | Not present | — |

**Checks run in this revision:** `python3 -m json.tool` over the Mahak suite,
`mahak validate` and `mahak plan` on the suite, and a JSON parse of the example
contracts. No Dynamo program has been built or executed, and no benchmark
numbers have been collected.

## Roadmap

| Phase | Deliverable | Exit condition |
| --- | --- | --- |
| 1 | Specification, glossary, facet catalogue, example corpus, Pebble bindings, Mahak profile | This revision. |
| 2 | `Dynamo.toml` schema, `dynamo init`, `dynamo-init.c`, contract validator on `valijson` | `dynamo check` validates every example project. |
| 3 | `ldynamo` host: CCAMR embedding, AST ingestion, facet dispatch, C11 ABI emission | One example builds a generated IR from its facet scripts. |
| 4 | Pebble adapters for analysis, rewrite, proof and synthesis | Each of the four facets runs against a real Pebble. |
| 5 | IR builders, verifiers, documentation generator, executed end-to-end test | A test builds, analyses, rewrites, verifies and documents one IR. |

## Open decisions

1. **TOML schema version.** The keys in `03-defining-an-ir.md` are a proposal.
   Pin `dynamo.ir/v1` before the first driver release and record the version in
   every example.
2. **Facet ABI.** Whether facet scripts return a table (as in the examples) or
   register themselves through `ldynamo` callbacks.
3. **Contract schema URIs.** Whether `$id` values are URNs, repository-relative
   paths or URLs, and where versioned schemas are stored.
4. **Normalised control-plane model.** The shape of the internal representation
   that generators consume; Archon's ASIR is the precedent.
5. **Driver CLI.** The verb table is provisional; settle it before writing
   examples that name commands.
6. **Adapter trust levels.** What evidence upgrades an `external` adapter to
   `checked`, and who records it.
7. **Measurement integration.** Which driver verbs emit `MAHAK-METRIC` records
   and how cost contracts are versioned.

Resolve one decision here, then update the affected examples, bindings and
documents in the same change. Do not let an example silently adopt a different
answer.
