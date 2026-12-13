# tools/gates — Dynamo validation gates

[dynamo-gates.sh](dynamo-gates.sh) runs the validation gates of
cornerstone/Dynamo/AGENTS.md §8 — the checks an agent's change is measured
against until a Dynamo driver exists:

1. `python3 -m json.tool` over every JSON contract and schema under
   cornerstone/Dynamo (excluding the validator suite's two intentionally
   malformed fixtures and the host invalid-input corpus);
2. a YAML parse over [../../interop/PEBBLE_BINDINGS.yaml](../../interop/PEBBLE_BINDINGS.yaml)
   and validation of the root [MANIFEST.yaml](../../../../MANIFEST.yaml) with `scripts/manifest.py validate`;
3. YAML and CSV contracts validated against their `*.schema.json` from their
   canonical JSON views (docs/04 §4.1, §4.7) with Valijson — the
   C++ validator ([../validator/README.md](../validator/README.md)) covers the
   JSON documents directly;
4. every Pebble path named in `interop/PEBBLE_BINDINGS.yaml` exists in the
   checkout;
5. a relative-link check over the markdown introduced with the validator and
   gates, plus `docs/04-contracts.md`;
6. `dynamo-validate --project` over the example projects and
   `dynamo-validate pipeline.json pipeline.schema.json` for the
   [standalone strict pipeline example](../../examples/13-strict-pipeline/README.md).
   The validator is freshly built in a temporary directory on every run.
   The host's `dynamo.agent.strict_example_test` checks execution separately;
7. `mahak validate moonstone/mahak/suites/dynamo-ir.json`. This validates the
   opt-in profile; it never runs a benchmark.

The script builds `fy-tool` from `third_party/libfyaml`, the Valijson-backed
validator, and Mahak from `moonstone` in a temporary directory. To reuse
existing builds set `DYNAMO_FY_TOOL` and `DYNAMO_MAHAK` to their executables;
`DYNAMO_GATE_JOBS` controls build parallelism. YAML is first parsed with
duplicate keys rejected, then converted using libfyaml's YAML 1.1
PyYAML-compatible scalar resolution. Python and CMake are still required, but
PyYAML is not.

**Status: implemented (Phase 2).** usage: `tools/gates/dynamo-gates.sh`;
exit 0 when all gates pass, 1 otherwise.
