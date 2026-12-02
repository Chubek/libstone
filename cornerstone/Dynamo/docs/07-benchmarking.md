# 7. Benchmarking (opt-in)

Dynamo does not measure anything by default. A benchmark is run only when a
user explicitly asks for measurements of one or more IRs. The profile lives in
`moonstone/mahak`, not in Dynamo, so that Mahak remains the single owner of
sessions, statistics and trend reporting.

## 7.1 The profile

`moonstone/mahak/suites/dynamo-ir.json` is a strict Mahak v1 manifest with
`id: dynamo-ir`. It is used with `--profile dynamo`, which keeps Dynamo
sessions in their own history store:

```sh
mahak validate moonstone/mahak/suites/dynamo-ir.json
mahak plan moonstone/mahak/suites/dynamo-ir.json --format json
mahak run moonstone/mahak/suites/dynamo-ir.json \
  --profile dynamo \
  --store /tmp/dynamo-profile \
  --param dynamo="$PWD/build/dynamo"
mahak history --profile dynamo --store /tmp/dynamo-profile --metric wall
```

`dynamo` is a parameter, so the same file measures a baseline build and a
candidate build without editing the suite. The manifest validates and plans
without a driver; running it requires one.

## 7.2 What is compared

| Target | Meaning |
| --- | --- |
| `dynamo-control` | Build the IR and check it, with no facet. This is the cost-of-nothing baseline. |
| `dynamo-analysis` | Build the IR and run the analysis facet over a validated contract. |
| `dynamo-rewrite-proof` | Build the IR, run a rewrite and discharge its obligation. |

Four benchmarks cover a linear IR, a graphical SSA IR, a stack VM and a
bounded synthesis search. Their fixtures are the example projects themselves,
so the measured inputs remain the authoritative copies rather than duplicated
benchmark inputs.

## 7.3 Metrics

| Metric | Source | Meaning |
| --- | --- | --- |
| `wall` | Mahak | End-to-end execution of the facet, primary metric. |
| `compile_wall` | Mahak | Control-plane construction time. |
| `ir_nodes` | Driver | Number of IR nodes after normalisation. |
| `candidates` | Driver | Number of synthesis candidates examined. |

Driver metrics are emitted on stdout or stderr as one-line records:

```text
MAHAK-METRIC {"name":"ir_nodes","unit":"nodes","value":128}
MAHAK-METRIC {"name":"candidates","unit":"count","value":37}
```

Mahak collects these alongside its own `wall`, `cpu_user`, `cpu_system` and
`max_rss` measurements. `ir_nodes` and `candidates` have `neutral` direction:
they describe the workload, not an objective. An oracle failure invalidates
the timing samples for that case instead of dropping them.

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
