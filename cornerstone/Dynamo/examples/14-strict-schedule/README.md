# Strict project schedule

**Executable project.** This directory is a complete `dynamo.ir/v1` project
whose pipeline is a *user-authored* strict schedule, `contracts/schedule.json`
(`dynamo.pipeline-strict/v1`). The public driver reads it, validates it and runs
it; no C++ code knows this example exists.

## What runs

```
dynamo execute examples/14-strict-schedule            # discover the declared schedule
dynamo execute examples/14-strict-schedule --schedule examples/14-strict-schedule/contracts/schedule.json
dynamo execute --replay REPORT.json                   # re-check a recorded report
dynamo check examples/14-strict-schedule              # manifest + contract schemas
```

The four stages are chained by artifacts, not by names:

| Stage | Facet | Adapter | Consumes | Publishes |
| --- | --- | --- | --- | --- |
| `ingest` | `ingest` | `ingest.model` | — | `source` (`program`) |
| `transform` | `transform` | `transform.rewrite` | `source` | `target` (`program`) |
| `certify` | `proof` | `certify.equivalence-claim` | `source`, `target` | `certificate` (`certificate`) |
| `authorize` | `rewrite` | `authorize.replay` | `source`, `target`, `certificate` | `accepted` (`program`) |

1. **ingest** instantiates the *declared* semantics of `add` from
   `addzero.sem.json` with `params.bind = {"a": "x", "b": "0"}`, giving
   `(Add 8 (Var 8 "x") (Const 8 0))` (`a02` ingest + `a14` substitution).
2. **transform** applies the project's `dynamo.rewrites/v1` rule `add_zero`
   through `a05::apply`, giving `(Var 8 "x")`. Only an equivalence the rewrite
   engine can itself re-check is adopted.
3. **certify** builds a `dynamo.pipeline-replay/v1` certificate whose two terms
   are read from the *actual* `source` and `target` payloads, over the
   `ob-equiv` domain (width 8, variable `x`, 256 assignments). A certificate is
   a claim; it proves nothing here.
4. **authorize** republishes the proposal under the obligation's target name
   `accepted`. `a10::strict::execute_strict` then rebuilds the obligation from
   the published bytes, binds the certificate to them and replays the witness
   over all 256 inputs. Only a verified replay publishes `accepted`.

The resulting `dynamo.facet-execution/v2` report records, per stage, the exact
artifact ids and provenance seals it consumed and published, the obligation, the
evidence scheme, the verdict (`not-required` / `proved` / `refused` /
`not-run`) and the producing engine. `--replay` re-checks that report in a fresh
process: it recomputes every content hash and provenance seal, re-checks the
dependency edges and re-executes the obligation from the recorded payloads. It
does **not** re-run ingest or the rewrite engine.

## What is illustrative

- `addzero.h` is a C11 ABI *declaration* with no implementation; nothing links
  against it.
- `facets/semantic.addzero.lua` is a declarative CCAMR-style companion. The
  authoritative semantics are the canonical `dynamo.semantic-model/v1`
  declaration in `addzero.sem.json`; the Lua file is never executed.
- The obligation is one small 8-bit identity. Replay is bounded (20 bits /
  4 variables, exhaustive or affine/polynomial), not an SMT proof for
  arbitrary widths, and says nothing about 64-bit rules.

## Commands with expected shape

```sh
cd cornerstone/Dynamo
python3 driver/dynamo check examples/14-strict-schedule
python3 driver/dynamo execute examples/14-strict-schedule > report.json
python3 driver/dynamo execute --replay report.json
```

`dynamo check` validates the manifest and every contract against its closed
schema, including `contracts/schedule.schema.json`. `dynamo execute` exits
non-zero when a stage is refused; the report still names every published
artifact and every refusal reason. `dynamo execute --replay` exits non-zero when
the recorded report is altered, incomplete or inconsistent.

`host/tests/strict_driver_cli.py` is the CTest-style regression for this
project (registered as `dynamo.strict-driver-cli` once the pending snippet is
applied). See `docs/21-strict-project-schedules.md`.
