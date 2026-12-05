# 09 — wave: an IR added with public semantic declarations only

`wave` is a **predicated dataflow IR** — a representation that is genuinely
distinct from the built-in `linear`, `tree`, `graphical`, `stack_vm` and
`register_vm` kinds. It is added to Dynamo **without any hardcoded C++ opcode
entry**: the entire operation catalogue, typing, traits, effects and executable
semantics live in the public declaration [`dialect.sem.json`](dialect.sem.json)
(protocol `dynamo.semantic-model/v1`), validated by
[`contracts/dialect.schema.json`](contracts/dialect.schema.json).

Because every engine consumes the same canonical `dynamo::sem::SemanticModel`
(`host/include/dynamo/semantic.hpp`), the moment this declaration is loaded the
IR automatically acquires:

| Capability | Owning agent / subsystem | Evidence |
| --- | --- | --- |
| Interpretation (modular, budgeted, UB-free) | A08 `effect_interp.hpp` | `dialect_demo_test.cpp` |
| Abstract interpretation / analysis | A04 `abstract_analysis.hpp` | `dialect_demo_test.cpp` |
| Rewriting / optimization | A05 `rewrite_engine.hpp` | `dialect_demo_test.cpp` |
| Proof / translation validation | A06 `proof_engine.hpp` | `dialect_demo_test.cpp` |
| Bounded synthesis / superoptimization | A07 `synthesis_engine.hpp` | `dialect_demo_test.cpp` |
| Generic builders, type checking, C11 emission | A03 `ir_gen.hpp` | `dialect_demo_test.cpp` |
| Verified lowering to a second IR | A09 `lowering.hpp` | `dialect_demo_test.cpp` |

The second, genuinely distinct IR is [`threeaddr.sem.json`](threeaddr.sem.json)
(linear three-address code). [`contracts/lowering.contract.json`](contracts/lowering.contract.json)
declares a typed `wave -> threeaddr` mapping. Most pairs share a canonical
`SemExpr` (`identity`); `wneg -> neg` is an `equivalence` pair whose semantics
differ (`Neg(x)` vs `Sub(0, x)`) and must be discharged by translation
validation, producing a versioned, independently checkable certificate.
[`contracts/pipeline.json`](contracts/pipeline.json) declares a dependency-aware
facet schedule consumed by A10.

Status: **implemented and executed** by the integration test
`host/tests/dialect_demo_test.cpp` (see `docs/IMPLEMENTATION_MATRIX.md`). This is
not an illustrative adapter: the declarations are real inputs to real engines.

Backwards compatibility: `Dynamo.toml` pins `dynamo.ir/v1` and uses the standard
manifest keys; no existing driver verb or public interface was changed.
Benchmarking (`benchmark.enabled = false`) remains opt-in.

From the Dynamo root, the explicit [strict schedule](strict-schedule.json)
analyzes the bound `wneg(4)` and lowers it to `threeaddr.neg(4)`. Replay
derives the `Neg` and `Sub` terms from the two concrete operation payloads and
authorizes the target before the last analysis reads it. This proof covers the
ground application; it does not generalize to every Wave program.

```sh
python3 driver/dynamo execute examples/09-wave-dialect \
  --schedule examples/09-wave-dialect/strict-schedule.json > wave-report.json
python3 driver/dynamo execute --replay wave-report.json
```
