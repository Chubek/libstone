# data-envelope

Header: [`mulib-data-envelope.h`](../kernels/mulib-data-envelope.h). Define `MULIB_IMPL_DATA_ENVELOPE` once.

Implementation dependencies: BUFFER, UTF8, CRC32, SHA.

See [Logical envelope metadata and integrity](data-exchange-envelopes.md#logical-envelope-metadata-and-integrity) for capabilities,
restrictions, API contracts and build/verification instructions.

The combined standalone test is [test-data-exchange-envelopes.c](../tests/test-data-exchange-envelopes.c).
