# External Data Representation (XDR)

[Header](../kernels/mulib-xdr.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_xdr_get_word/put_word` encode big-endian 32/64-bit words (including signed integer and IEEE floating-point raw bits), `get_bool/put_bool` strictly validate Boolean 0/1. `get_opaque/put_opaque` support fixed or length-prefixed opaque payloads and mandatory zero padding to a multiple of four bytes. `get_string/put_string` validate ASCII strings. For fixed reads, limit is the exact opaque field size; for counted reads, it bounds the size in the prefix.

Compose schema-discriminated unions/arrays/structs from the primitives; application schemas are external, not inferred. Quadruple precision floats and an XDR IDL compiler are not included.

[Wire specification](https://www.rfc-editor.org/rfc/rfc4506.html).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
