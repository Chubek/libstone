# cose

Header: [`mulib-cose.h`](../kernels/mulib-cose.h). Define `MULIB_IMPL_COSE` once.

Implementation dependencies: CBOR native (inline), BUFFER, UTF8, SECRET_CORE, SECRET_CRYPTO.

See [Authenticated formats: JOSE and COSE](data-exchange-envelopes.md#authenticated-formats-jose-and-cose) for capabilities,
restrictions, API contracts and build/verification instructions.

The combined standalone test is [test-data-exchange-envelopes.c](../tests/test-data-exchange-envelopes.c).
