# tools/gates — Dynamo validation gates

[dynamo-gates.sh](dynamo-gates.sh) runs the validation gates of
cornerstone/Dynamo/AGENTS.md §8 — the checks an agent's change is measured
against until a Dynamo driver exists:

1. `python3 -m json.tool` over every JSON contract and schema under
   cornerstone/Dynamo (excluding the validator suite's two intentionally
   malformed fixtures);
2. a YAML parse over [../../interop/PEBBLE_BINDINGS.yaml](../../interop/PEBBLE_BINDINGS.yaml)
   and validation of the root [MANIFEST.yaml](../../../../MANIFEST.yaml) with `scripts/manifest.py validate`;
3. YAML and CSV contracts validated against their `*.schema.json` from their
   canonical JSON views (docs/04 §4.1, §4.7) with python `jsonschema` — the
   C++ validator ([../validator/README.md](../validator/README.md)) covers the
   JSON documents directly;
4. every Pebble path named in `interop/PEBBLE_BINDINGS.yaml` exists in the
   checkout;
5. a relative-link check over the markdown introduced with the validator and
   gates, plus `docs/04-contracts.md`;
6. `dynamo-validate --project` over the example projects and
   `dynamo-validate pipeline.json pipeline.schema.json` for the
   [standalone strict pipeline example](../../examples/13-strict-pipeline/README.md).
   The host's `dynamo.agent.strict_example_test` checks execution separately;
7. `mahak validate moonstone/mahak/suites/dynamo-ir.json` when a `mahak`
   binary is on PATH — skipped with a notice otherwise. This is a schema
   check of the opt-in profile, never a benchmark run.

**Status: implemented (Phase 2).** usage: `tools/gates/dynamo-gates.sh`;
exit 0 when all gates pass, 1 otherwise.
