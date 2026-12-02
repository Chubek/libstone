# Benchmarking pointer

Dynamo does not keep a local copy of a benchmark suite. Mahak is the single
owner of sessions, statistics and trend reporting, so the profile lives there:

- Suite: [`moonstone/mahak/suites/dynamo-ir.json`](../../../moonstone/mahak/suites/dynamo-ir.json)
- Suite notes: [`moonstone/mahak/suites/README.md`](../../../moonstone/mahak/suites/README.md)
- Contract: [`../docs/07-benchmarking.md`](../docs/07-benchmarking.md)

Run it **only when a user explicitly asks for measurements**:

```sh
mahak validate moonstone/mahak/suites/dynamo-ir.json
build/dynamo bench --plan
build/dynamo bench --store /tmp/dynamo-profile
```

Use the driver from a standalone Dynamo build and put `mahak` on `PATH` or
pass `--mahak PATH`. Planning and the regular test suite take no measurements.

This directory intentionally contains only this README. Keeping fixtures,
manifests and sessions in one place avoids two copies of the same measurement
definition drifting apart.
