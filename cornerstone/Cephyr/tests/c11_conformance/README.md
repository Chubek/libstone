# C11 conformance fixtures

Clause-indexed positive/negative C11 frontend cases. The manifest is
[`cases.json`](cases.json); the runner is
[`../test_c11_conformance.py`](../test_c11_conformance.py). See
[`docs/C11_CONFORMANCE.md`](../../docs/C11_CONFORMANCE.md) for the format,
coverage table, and known limits.

Run from the repository root:

```sh
python3 cornerstone/Cephyr/tests/test_c11_conformance.py \
    --cephyr build/cephyr-profiles-make/cephyr
```

Every case cites its ISO/IEC 9899:2011 clause in both the source comment and
the manifest entry. Negative cases assert a stable diagnostic code and message
fragment; the runner exits nonzero on any mismatch.
