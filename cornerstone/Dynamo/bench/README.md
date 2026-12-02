# Benchmarking pointer

Dynamo does not keep a local copy of a benchmark suite. Mahak is the single
owner of sessions, statistics and trend reporting, so the profile lives there:

- Suite: [`moonstone/mahak/suites/dynamo-ir.json`](../../../moonstone/mahak/suites/dynamo-ir.json)
- Suite notes: [`moonstone/mahak/suites/README.md`](../../../moonstone/mahak/suites/README.md)
- Contract: [`../docs/07-benchmarking.md`](../docs/07-benchmarking.md)

Run it **only when a user explicitly asks for measurements**:

```sh
mahak validate moonstone/mahak/suites/dynamo-ir.json
mahak run moonstone/mahak/suites/dynamo-ir.json \
  --profile dynamo \
  --store /tmp/dynamo-profile \
  --param dynamo="$PWD/build/dynamo"
```

The suite validates and plans without a Dynamo driver. Running it requires the
planned `dynamo` executable; until that exists, a run records a harness
failure rather than a result. No numbers have been collected for this profile.

This directory intentionally contains only this README. Keeping fixtures,
manifests and sessions in one place avoids two copies of the same measurement
definition drifting apart.
