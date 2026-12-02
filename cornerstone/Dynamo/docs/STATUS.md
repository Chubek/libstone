# Status and roadmap

Dynamo includes a standalone driver and host library. This file records
completion and open decisions for the implementation and example corpus.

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
| `ldynamo` host library | Implemented for linear control-plane declarations | `host/include/`, `host/src/`, `01-architecture.md` |
| `Dynamo.toml` schema | Implemented, pinned `dynamo.ir/v1` | `driver/schema/dynamo-ir-v1.schema.json`; enforced by `dynamo check` |
| Data-plane contract validator | Implemented | `tools/validator/` (valijson); invoked by `dynamo check` |
| Driver verbs | `init`, `check`, linear `build`, and facet descriptor lookup implemented; `verify`, `bench`, `doc` planned | `03-defining-an-ir.md` §3.7; `driver/dynamo` |
| Generated IR artifacts | C11 operation-descriptor header for linear IRs; execution, builders, verifiers, and documentation planned | `host/src/emit_c11.cpp` |
| CMake targets | Standalone host, driver companions, and tests | `host/CMakeLists.txt` |
| Driver test suite | Written, passing | `driver/tests/run.sh` (21 checks) |
| Validation gates (`AGENTS.md` §8) | Implemented, passing | `tools/gates/dynamo-gates.sh` (12 checks: JSON tooling, YAML registries, Pebble paths, link check, conformance run) |
| Validator test suite | Written, passing | `tools/validator/tests/run-tests.sh` (14 checks) |
| Analysis facet adapter | Implemented against real Wetstone SCCP | `host/src/adapters/analysis.cpp`, `host/tests/analysis_test.cpp` |
| Synthesis facet adapter | Implemented against real `headstone/SMTLIB2` (bounded CEGIS enumeration, per-candidate equivalence check) | `host/src/adapters/synthesis.cpp`, `host/tests/synthesis_test.cpp`; `examples/06-smt-superopt/contracts/grammar.json` |
| Rewrite facet adapter | Implemented against real `blackstone` (`blackstone.h` C API + `lrewrite` kernels over a single-block SSA lift) | `host/src/adapters/rewrite.cpp`; `examples/01-linear-3ac/contracts/rewrites.json` |

**Checks run in this revision:** `python3 -m json.tool` over the Mahak suite
and over `driver/schema/dynamo-ir-v1.schema.json`; `mahak validate` and
`mahak plan` on the suite; a JSON parse of the example contracts;
`driver/tests/run.sh` (21 checks: init, scaffold IPC, schema rejections,
`dynamo check` over every example); the data-plane validator
(`tools/validator`) run through `dynamo check` on every example. The standalone CTest suite passes (6/6),
including generating the `01-linear-3ac` header
and compiling and running a C11 consumer of its operation descriptors. The
analysis facet now runs against real Wetstone (`wetstone::df::sccp`); the
synthesis facet runs against real `headstone/SMTLIB2`, and
`dynamo facet synthesis --run --contract
examples/06-smt-superopt/contracts/grammar.json examples/06-smt-superopt`
reports `proved` for the candidate `ADDI(x, 1)`. The rewrite facet runs
against real Blackstone: `dynamo facet rewrite --run --contract
examples/01-linear-3ac/contracts/rewrites.json examples/01-linear-3ac`, run from
the repository root with no environment variable, reports `status: applied`,
`changed: true` and rewrites the `add`-zero program to `copy` via the `add_zero`
kernel. The contract's `"kernels": "blackstone/kernels"` is resolved relative to
the working directory and its ancestors, so no absolute machine path is baked
in. Benchmarks remain unrun.

Phase 2 exit condition status: `dynamo check` passes all six example
projects, with schema validation, referenced-file checks and the data-plane
contract validator (`tools/validator`) all live.

Phase 4 exit condition status: met. `dynamo facet <kind> --run --contract
...` returns a real result from a real Pebble for each of the four facets, and
the CTest suite exercises each adapter:

| Facet | Command (run from the repository root) | Result |
| --- | --- | --- |
| analysis | `dynamo facet analysis --run --contract examples/01-linear-3ac/contracts/constants.json examples/01-linear-3ac` | `complete`; Wetstone SCCP facts `r0=2 r1=40 r2=top r3=bottom` |
| rewrite | `dynamo facet rewrite --run --contract examples/01-linear-3ac/contracts/rewrites.json examples/01-linear-3ac` | `applied`; `add`→`copy` via the `add_zero` kernel |
| proof | `dynamo facet proof --run --contract examples/02-graphical-ssa/contracts/obligation.json examples/02-graphical-ssa` | `proved`; negated goal `unsat` on `headstone/SMTLIB2` |
| synthesis | `dynamo facet synthesis --run --contract examples/06-smt-superopt/contracts/grammar.json examples/06-smt-superopt` | `proved`; candidate `ADDI(x, 1)` |

The standalone CTest suite passes 6/6 (`dynamo.ccamr-ingest`, `dynamo.model`,
`dynamo.analysis`, `dynamo.proof`, `dynamo.synthesis`, `dynamo.integration`).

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
2. **Facet ABI.** Phase 3 reads returned tables statically and indexes
   descriptors by kind and name. The backend callback ABI remains open.
3. **Contract schema URIs.** Whether `$id` values are URNs, repository-relative
   paths or URLs, and where versioned schemas are stored.
4. **Normalised control-plane model.** The initial linear model preserves
   operation order, uses operation names as identifiers, and carries ordered
   operands and optional result types. Models for other IR kinds remain open.
5. **Driver CLI.** **Resolved:** the §3.7 verb table is final for v1:
   `init`, `check`, `build`, `facet`, `verify`, `bench`, `doc`. `build` and
   `facet` currently cover linear descriptors; `verify`, `bench`, and `doc`
   remain planned.
6. **Adapter trust levels.** What evidence upgrades an `external` adapter to
   `checked`, and who records it.
7. **Measurement integration.** Which driver verbs emit `MAHAK-METRIC` records
   and how cost contracts are versioned.

Resolve one decision here, then update the affected examples, bindings and
documents in the same change. Do not let an example silently adopt a different
answer.
