# Verification report

## Environment and test gates

- Linux, GCC/G++ 14.2; C11, strict `-Wall -Wextra -Wpedantic -Werror -O2`
- C++17 declaration-only aggregate (all 83 added public headers) and linked C11
  implementation/C++17 consumer executed successfully.
- `make -C millstone check-exchange`: passed all 11 portable regression
  executables, registry example, C++ consumer, and C/C++ header checks.
- Standalone Millstone CMake 3.31.6, optional unrelated subsystems disabled:
  14/14 focused CTest tests passed, including OpenSSL-backed COSE tests.
- `make -C millstone check-exchange-openssl`: passed using OpenSSL 3.5.10.
- All new families exercised with ASan/UBSan; LeakSanitizer disabled on this
  environment. No claim of exhaustive fuzzing or formal verification.
- Existing strict C regressions `test_data_codecs`, `test_data_text`,
  `test_binary_formats`, `test_binary_formats_alloc`, and
  `test_compression_codecs` passed. Existing gRPC-Web, SOAP and JSON-RPC
  HTTP regression fixtures also passed; existing ASDL/WebIDL examples ran.

## Focused hostile-input and reference checks

- Typed registry: 15,000 random hostile-input probes, exact JSON number and
  Unicode cases, loss policy, graph shape and deterministic fingerprints.
  9,063 independent cross-format comparisons (Python JSON, cbor2, MessagePack).
- Binary formats: 8,000 randomized inputs across 11 validators; 6,000
  independently generated binary messages and six native writer outputs
  checked against reference libraries (CBOR2, MessagePack, PyMongo BSON,
  py-UBJSON, Amazon Ion, official Python FlexBuffers); additional 1,000
  Binn upstream-generated documents and a native writer output checked
  against upstream C.
- Textual profiles: 7,680 malformed-input smoke-fuzz parser calls plus
  round trips, lexical rejection and profile-specific assertions.
- Schema/IDLs: 26 JSON Schema cases, 40+ record/compatibility assertions,
  5,000 deterministic mutated IDL parser calls; 12 native XML validation
  cases using libxml2 2.14.6 as supplied by lxml.
- Schema-directed wire: 20,000 malformed probes; 10 independent fixture
  comparisons (Avro, Thrift Binary/Compact, DER, OER, XER, UPER, Cap'n
  Proto, FlatBuffers, Protobuf).
- Envelopes: 3,075 COBS round trips, 4,096 deterministic malformed parser
  inputs, independent HMAC/AES-GCM/COSE wire vectors, tamper rejection,
  real OpenSSL Ed25519 Sign1 and AES-256-GCM checks.
- Containers: embedded independent fixtures tested without Python; fresh
  oracle generation and C read/write checks passed against NumPy 2.3.5,
  PyArrow 25.0.1, SafeTensors 0.8.0, fastavro 1.14.0, GGUF Python 0.19.0
  and Zarr 2.18.7. Native HDF5 1.14.5 and NetCDF 4.9.3 dataset read/write
  tests passed with installed runtime libraries and matching development
  headers. Native optional Make/CMake gates require normal development
  packages installed; native adapter tests were executed directly here.

## Reproduce

From the repository root after applying:

```sh
make -C millstone check-exchange
make -C millstone check-exchange-openssl
# Optional library development packages:
make -C millstone check-exchange-xml
make -C millstone check-exchange-containers-native
```

Optional independent Python interoperability fixtures are in
`millstone/tests/check-exchange-transcode.py`,
`check-binary-exchange-interop.py`, `check-schema-directed-wire.py`, and
`exchange/containers-oracles.py`. Each documents its reference dependencies.
The container guide documents a full native/oracle run.

For a focused CMake configuration:

```sh
cmake -S millstone -B build/exchange \
  -DMULIB_BUILD_TESTS=ON -DMULIB_BUILD_TOOLS=OFF \
  -DMULIB_BUILD_MUW3=OFF -DMULIB_BUILD_SHIRAZ=OFF -DMULIB_BUILD_VIRTIO=OFF
cmake --build build/exchange --target \
  mulib_test-exchange-core mulib_test-exchange-binary \
  mulib_test-exchange-binary-formats mulib_test-exchange-schema-wire \
  mulib_test-exchange-idl-json-schema mulib_test-exchange-idl-record-schemas \
  mulib_test-exchange-idl-fuzz mulib_test-data-exchange-text \
  mulib_test-data-literal mulib_test-data-exchange-envelopes \
  mulib_exchange_containers mulib_exchange_headers mulib_exchange_cpp \
  mulib_data_exchange_example
ctest --test-dir build/exchange --output-on-failure \
  -R '^mulib_(test-exchange-|test-data-exchange-|test-data-literal|exchange_(containers|headers|cpp)$|data_exchange_example$)'
```

Optional CMake switches: `MULIB_BUILD_EXCHANGE_XML_TESTS`,
`MULIB_BUILD_EXCHANGE_OPENSSL_TESTS`, and
`MULIB_BUILD_EXCHANGE_CONTAINER_NATIVE_TESTS`.

## Patch integrity

Nine Git-format patches apply in order to the exact pinned base. The combined
diff is provided for alternative application, and manifest path/dependency
checks passed for all 83 new public headers. A full monorepo build, arbitrary
external schema/plugin inputs, complete specification conformance, and
production security certification were not performed.

Verified clean `git am` replay: expected and replayed tree `eddce4ab39b5a8bec453305dde18deb201437a61`.
The combined diff also passed `git apply --check` on the clean base.
