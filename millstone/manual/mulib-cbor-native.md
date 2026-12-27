# Native CBOR

[Header](../kernels/mulib-cbor-native.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_cbor_native_next(c,item)` reads and validates a complete CBOR item from a cursor, allowing concatenated sequences; `mulib_cbor_native_validate(p,n)` requires one exact item. Supports all major types, unsigned/negative integers, definite and indefinite byte/text strings, definite and indefinite arrays/maps, semantic tags, booleans, null, undefined/simple values, and raw IEEE half/single/double bits.

CBOR negative integers use mathematical value `-1-number`. For floats, `tag` is bit width and `number` is the bit pattern; for ordinary arrays and maps `number` counts values or pairs and `payload` contains encoded children. A tag has its tag number in `number` and wrapped item in `payload`. Indefinite items have `tag=UINT64_MAX`; their payload excludes the break byte and consists of encoded children/chunks (even for strings); `number` counts chunks, values or map pairs.

Use `mulib_cbor_native_put_head(b,major,value)`, `mulib_cbor_native_put_string(b,text,p,n)`, `mulib_cbor_native_put_simple` and `mulib_cbor_native_put_float_bits` to compose definite items, then validate the finished message. Integer headers are emitted in shortest form. The scanner is structural, not a deterministic-encoding checker: map key order/duplicates, semantic tag constraints and preferred float encodings are left to higher layers. The older `mulib-cbor.h` JSON-profile API is unchanged.

[Wire specification](https://www.rfc-editor.org/rfc/rfc8949.html).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
