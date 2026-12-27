# Amazon Ion binary 1.0

[Header](../kernels/mulib-ion-binary.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_ion_binary_next` reads one typed Ion 1.0 value after the version marker; `mulib_ion_binary_validate` validates a version-marked stream including repeated version markers and NOP padding. Supports typed null, bool, arbitrary-size raw sign/magnitude integers, float bits, decimal raw exponent/coefficient (bounded exponent), symbol IDs, UTF-8 strings, opaque clobs/blobs, lists/sexps, structs including sorted struct encoding, and annotation wrappers. Whole-second timestamps are checked for calendar/time field structure; fractional timestamp coefficients, Ion 1.1 and unresolved symbol dictionary semantics are not supported. The item tag is the Ion type code and negative integer `number` is magnitude when it fits 64 bits; larger magnitudes remain in raw payload. The float width is the payload length (0, 4, or 8 bytes). Raw annotated payload includes the annotation-byte count, symbol IDs and child value; a struct payload contains symbol IDs preceding values.

`mulib_ion_varuint/varint`, `mulib_ion_put_varuint` implement bounded VarUInt and VarInt fields. `mulib_ion_binary_put_version/put_null/put_bool/put_value/put_int` compose wire values. Higher layers resolve local/shared symbol tables and interpret decimal/timestamp semantics.

[Wire specification](https://amazon-ion.github.io/ion-docs/docs/binary.html).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
