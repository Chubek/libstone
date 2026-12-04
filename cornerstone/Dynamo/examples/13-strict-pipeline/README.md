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
arbitrary widths. This example does not run CCAMR Lua, an optimizer, or
`dynamo execute`: the latter does not route strict documents through this API.
The test is standalone and is not yet registered with CTest; integration must
add it to the explicit host test allowlist and supply the document path.
