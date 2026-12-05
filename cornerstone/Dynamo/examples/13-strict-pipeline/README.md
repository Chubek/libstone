# Strict, replay-bound pipeline

**Executable C++ host example.** `pipeline.json` uses
`dynamo.pipeline-strict/v1`, not the legacy `dynamo.pipeline/v1` format.
The host in `../../host/tests/strict_example_test.cpp` reads this document and
calls the public `dynamo::sem::a10::strict::execute_strict_text` API. It
provides an explicit stage runner and a resolver acknowledging each dependency's
current provenance.

The stages ingest the expression `x + 1`, construct a certificate claiming
equivalence to `1 + x`, and propose the latter as a rewrite. Both expressions
are 8-bit bit-vectors. The executor binds the certificate to the actual input
and output semantics and the `commute` obligation, replays the claim over the
finite domain, and publishes the target only on acceptance. The certificate
and the producer's `verified` flag are not trusted as proof. Tests also remove
the certificate, forge a self-consistent certificate for `x + 1 == x + 2`,
and substitute an output different from the one certified; each is refused
without publishing the target.

From the Dynamo root, using a C++20 compiler:

```sh
g++ -std=c++20 -O1 -Wall -Wextra -I host/include \
  host/tests/strict_example_test.cpp -o /mnt/warble/tempdir/opencode/strict-example
/mnt/warble/tempdir/opencode/strict-example examples/13-strict-pipeline/pipeline.json
```

The program exits nonzero if the document cannot be read or any check fails.
`pipeline.schema.json` is the example's closed JSON Schema; the strict parser
performs additional graph, typing, provenance and proof checks. Schema
validation alone is not authorization.

## Scope and integration

The runner constructs these two particular expressions and the certificate in
C++; the JSON specifies the pipeline and obligation, not a general executable
rewrite language or proof generator. Replay is bounded, not an SMT proof over
arbitrary widths. The host build also registers the C++ fixture as
`dynamo.agent.strict_example_test`.

The separate [`driver-schedule.json`](driver-schedule.json) exercises the same
commutation through the public driver with the model and rewrite contract
declared by example 14. From the Dynamo root:

```sh
python3 driver/dynamo execute examples/14-strict-schedule \
  --schedule examples/13-strict-pipeline/driver-schedule.json > commute-report.json
python3 driver/dynamo execute --replay commute-report.json
```

### Checking native bodies

The same strict C++ executor supports `x86-64-sysv-u32-equivalence` for source
and target artifacts both typed `x86-64-sysv-u32-body`. Each payload is a JSON
string of lowercase hex encoding the complete body, with no whitespace or
metadata. The obligation uses `width: 32` and `variables: ["x", "y"]`, and the
stage produces only its named target. Omit the `certificate` field: the
executor decodes the bytes and proves equality of the resulting affine
functions modulo \(2^{32}\). It refuses unsupported bodies and publishes the
exact hex payload it checked.

The proof covers the return value for two `uint32_t` arguments under SysV
AMD64. It assumes a valid return address and immutable, executable code. It
does not cover arithmetic flags, timing, relocations, or surrounding object
files. Consumers must use the exact checked bytes. See
`dynamo.agent.pipeline_authorization_test` for acceptance and refusal cases.
