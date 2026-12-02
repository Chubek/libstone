# 7. Benchmarking (opt-in)

Dynamo does not measure anything by default. A benchmark is run only when a
user explicitly asks for measurements of one or more IRs. The profile lives in
`moonstone/mahak`, not in Dynamo, so that Mahak remains the single owner of
sessions, statistics and trend reporting.

## 7.1 The profile

`moonstone/mahak/suites/dynamo-ir.json` is a strict Mahak v1 manifest with
`id: dynamo-ir`. `dynamo bench` runs this suite under the `dynamo` Mahak
profile. It uses `mahak` from `PATH` unless `--mahak PATH` is supplied and
passes the invoked Dynamo driver to Mahak. From the repository root:

```sh
mahak validate moonstone/mahak/suites/dynamo-ir.json
build/dynamo bench --plan --format json
build/dynamo bench --benchmark linear-3ac-constprop --store /tmp/dynamo-profile
mahak history --profile dynamo --store /tmp/dynamo-profile --metric wall
```

`--plan` expands the suite without executing the cases. Omit `--benchmark`
to select the entire suite. Mahak owns the history and case directories;
`--store` and `--work-root` override their locations. Dynamo forwards
Mahak's output and exit status, including a nonzero status on case failure.
To compare builds, invoke `bench` through each build's driver.

## 7.2 What is compared

| Case | Workflow |
| --- | --- |
| `linear-3ac-constprop` | Generate a C11 header and run Wetstone analysis over the example contract. |
| `graphical-ssa-equivalence` | Prove two typed SSA program contracts return the same value. |
| `stack-vm-execution` | Verify and run the checked integer stack program. |
| `smt-superopt-candidate` | Run bounded synthesis on the example's instruction grammar and check the candidate verdict. |

Mahak stages files from the example projects in the case work directory,
preserving their relative paths. The working commands can be smoke-tested
there without taking measurements.

## 7.3 Metrics

| Metric | Source | Meaning |
| --- | --- | --- |
| `wall` | Mahak | Wall time of the CLI command, including project validation and process startup. |
| `compile_wall` | Mahak | C11 header generation time for the linear case. |

An oracle failure invalidates the timing samples for that case instead of
dropping them.

## 7.4 Interpretability rules

- Warm-up runs are excluded; raw samples are retained.
- A measurement is comparable only when the execution fingerprint matches;
  incompatible sessions are included in trend output but labelled, never
  silently equated.
- An `unknown` verdict, an exhausted budget or a `spawn_failed` harness
  failure is not a performance result.
- A single observation is not a conclusion. Compare sessions with
  `mahak compare` and read the reported uncertainty before claiming an
  improvement.
- Cost data from a session is a contract with `provenance: "measured"`. It may
  inform an optimization objective, never a correctness claim.

## 7.5 Where it fits

`moonstone/prolific` supplies compiler and VM event profiles and Lua advice;
`novostone/CostCC` supplies learned cost ranking. Both can be bound to Dynamo
as cost sources through
[../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml). Mahak is
the measurement authority: it decides what a session is, what a regression is
and what evidence supports a comparison.

Dynamo's own [bench/README.md](../bench/README.md) is only a pointer to this
profile. No copy of the manifest is kept there, and no example enables it.
