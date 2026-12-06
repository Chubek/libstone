# HIR benchmark and tuning

`tune.py` measures the Cephyr HIR optimiser with Moonstone Mahak. It treats
`cephyr-hir` as a custom-command target and reads both process wall time and the
`MAHAK-METRIC` records that the tool writes on stderr.

## What is measured

| Metric | Meaning |
| --- | --- |
| `wall` | fresh-process wall time for HIR parsing, analyses, rewrites, scheduling and MachineIR lowering |
| `mir_bytes` | exact byte count of the emitted `archon-mir 1` text |
| `hir_bytes` | input HIR byte count |
| `scheduled_cycles` | sum of the per-block resource-constrained cycle estimate |
| `rewrites` | root operations rewritten |
| `peak_live` | maximum live values per block |

The cache is disabled (`--no-cache`) so the measurement is not satisfied by a
previous run. Every observation is a fresh process; Mahak's warm-up sample is
excluded and only observations marked valid are aggregated.

## Search

1. Round 1: all `--opt` levels (0, 1, 2, 3) and scheduler windows (4, 8, 16, 32).
2. Round 2: optimisation levels adjacent to the current best and window
   `{best/2, best, best*2}`.
3. Round 3: the same with window `best-2`, `best`, `best+2`.

Scheduling stays enabled. The score normalises speed, the cycle proxy and
storage against the best observed value and combines them as
`0.35 * wall + 0.35 * cycles + 0.30 * storage`.

## Outputs

- `tuned.json`: selected configuration, Pareto front, all measurements, round
  history and notes.
- `TUNED.md`: human-readable selected result and Pareto front.
- `results/`: generated Mahak manifests, session documents, history stores and
  work directories. These are reproducible artifacts, not source.

## Running

```sh
python3 cornerstone/Cephyr/hir/bench/tune.py --rounds 3 --repetitions 3
```

Override tools with `CEPHYR_HIR` and `MAHAK`. A missing binary is an error; the
script does not fabricate a result.

Wall time is sensitive to host load. The cycle and byte counters are
deterministic for a given binary and catalog, so a storage or cycle regression
is meaningful even when the wall ranking is noisy. Treat the selected point as
a measurement on this host, not a universal default.
