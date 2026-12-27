# FlexBuffers

[Header](../kernels/mulib-flexbuffers.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_flexbuffers_validate(p,n)` checks a root's packed type, widths, backward offsets, string terminators, vectors, and maps (sorted unique keys, matching key/value sizes). A bounded verifier checks depth and caps reference visits plus validated payload bytes at 8*input length to protect against hostile shared-reference DAGs. `mulib_flexbuffers_root` opens a reference; `scalar` reads null/bool/int/uint/float and indirect scalar/key/string/blob; `count`, `child` and `map_key` expose vectors, maps and typed/fixed vectors. Use these after validating the whole buffer. Deprecated typed string vectors are explicitly rejected.

`mulib_flexbuffers_put_scalar`, `put_bytes` and `put_uint_vector` emit complete root values; each buffer must be independently framed, or initially empty. A general map/heterogeneous vector builder with string interning is outside this writer profile. Signed integer bits use two's complement, and float bits retain precision. No conversion by coercion (e.g. interpreting strings as integers).

[Wire specification](https://flatbuffers.dev/flexbuffers/).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
