# HIR in Cephyr

Cephyr now has a standalone high-level IR tool, `cephyr-hir`, in
`cornerstone/Cephyr/hir`. It is a typed SSA representation with explicit block
arguments, target-independent analyses and rewrites, a resource-aware
scheduler, and a verified Archon MachineIR v1 emitter.

The full specification, catalog schema and limits are in
[`hir/README.md`](../hir/README.md).

## Pipeline position

```text
C frontend -> (future) HIR emission
HIR text   -> parse -> verify -> analyse -> rewrite -> schedule
           -> legalise -> Archon MachineIR v1 -> existing backend
```

The current C driver still lowers C directly to MachineIR. The HIR tool is
available for tests, experiments, architecture-independent optimisation and as
a stable boundary for a future frontend emission stage. It consumes HIR text
and produces verified MachineIR; it does not silently replace the C pipeline.

## Diagnostics

HIR is the first Cephyr consumer of the extended diagnostics collector:

- notes and fix-its are attached to the primary record,
- `--diagnostics=json` emits a structured document,
- `--diagnostics=sarif` emits SARIF 2.1.0,
- codes are stable (`hir.parse.*`, `hir.verify.*`, `hir.catalog.*`,
  `hir.schedule.*`, `hir.lower.*`).

Existing Cephyr diagnostics callers are unchanged; the original
`error(code, message, location)` form retains its output.

## Memoisation

- structural rewrite memo (shape plus constant facts),
- analysis memo keyed by the function's structural hash,
- content-addressed MIR cache keyed by source and the full catalog content.

The cache is disabled for benchmarking and can be disabled with `--no-cache`.

## QSynth and Mahak

`cornerstone/Cephyr/HIR.qs` is a 32-equation QSynth conformance probe for the
16-bit fragment of HIR's word algebra. `hir/bench/tune.py` uses Moonstone Mahak
to measure optimizer wall time, estimated cycles and emitted MachineIR bytes,
then writes `hir/bench/tuned.json` and `TUNED.md`.

## Tests

```sh
python3 cornerstone/Cephyr/hir/tests/test_hir.py
python3 cornerstone/Cephyr/hir/tests/test_catalog.py
python3 cornerstone/Cephyr/hir/tests/test_qsynth_probe.py
```

The same three tests are registered with CMake/CTest as `cephyr.hir`,
`cephyr.hir-catalog` and `cephyr.hir-qsynth`.
