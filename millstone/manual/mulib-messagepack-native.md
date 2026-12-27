# Native MessagePack

[Header](../kernels/mulib-messagepack-native.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_messagepack_native_next` and `mulib_messagepack_native_validate` read complete MessagePack items. Supports all defined wire forms including binary and extension payloads, fixints/uint64/int64, strings, arrays, maps, null/bool and both floating-point widths. Extension tag is the unsigned type byte (reinterpret per the Extension Type Registry); float tag is bit width. Negative integers are the sign-extended 64-bit two's-complement pattern. Array/map count and encoded child spans allow traversal without a JSON conversion.

The `put_uint`, `put_int`, `put_scalar`, `put_container` and `put_payload` functions with prefix `mulib_messagepack_native_` build wire values. Payload accepts a text, bytes, or ext kind; strings are checked UTF-8. Refuses reserved tags, truncated encodings and excessive nesting. No semantic interpretation of extension contents, map uniqueness or canonical encoding claim. The previous JSON-profile API in `mulib-messagepack.h` remains unchanged.

[Wire specification](https://github.com/msgpack/msgpack/blob/master/spec.md).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
