# Native BSON

[Header](../kernels/mulib-bson-native.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_bson_native_document(p,n,&elements)` validates one complete document, returning a borrowed span of encoded elements without size and final zero. Use `mulib_bson_native_next(c,&element)` to iterate fields; fields retain the wire type byte, key, encoded value and entire encoded element. Supports BSON 1.1 wire kinds, including int32/int64, datetime, timestamp, ObjectId, Decimal128, binary subtypes (including legacy subtype 2), regex, JavaScript and code-with-scope, old symbol/undefined/DBPointer, min/max keys and nested arrays/documents.

Use `mulib_bson_native_put_element` for explicitly encoded payloads, `mulib_bson_native_put_binary` for length-prefixed binary data, and `mulib_bson_native_put_document` to enclose a validated sequence. Verifies declared lengths, required terminators, UTF-8 strings and array index keys. No execution/semantic interpretation of regex/JavaScript, decimal interpretation, binary subtype policy or duplicate document key policy. The older JSON-profile `mulib-bson.h` remains unchanged.

[Wire specification](https://bsonspec.org/spec.html).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
