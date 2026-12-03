# 10 — forge-ir: the sizable core IR

Part of the **Forge** worked project (examples 10-12): a realistic, multi-level
retargetable IR/toolchain specification defined entirely through public
declarations + contracts.

`forge.sem.json` is a **34-operation** `dynamo.semantic-model/v1`
declaration (arithmetic, logic, shifts, comparisons, conversions, selection,
trapping division, memory and control). It is **executable**, not illustrative:

- `dynamo semantic forge.sem.json` reports the canonical model (op_count=34, validation_ok=true).
- `host/tests/forge_examples_test.cpp` loads it and drives `a01` validation,
  `a03` C11 generation, `a08` interpretation, `a04` analysis, `a05` rewriting,
  `a06` proof, `a07` synthesis and `a09` lowering over the SAME model.
- `dynamo check 10-forge-ir` validates the `dynamo.ir/v1` manifest + paired contracts.

Data-plane contracts (`constants.json`, `invariants.json`) are **document data**:
they are schema-validated by `dynamo-validate`, not executed. The CCAMR Lua facet
file is a **declarative companion** (labelled above), not an executable callback.
`Dynamo.toml` pins `dynamo.ir/v1` and keeps benchmarking opt-in.

Pebbles bound (documented, not reimplemented): headstone/CCAMR (profile),
tourchstone/xbind (C11 FFI), third_party/valijson (contract validation).
