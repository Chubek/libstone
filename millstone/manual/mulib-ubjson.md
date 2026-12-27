# Universal Binary JSON (UBJSON)

[Header](../kernels/mulib-ubjson.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_ubjson_next` and `mulib_ubjson_validate` validate ordinary and count-optimized arrays/objects, typed fixed-length numeric/char arrays/objects and typed zero-byte Boolean/null containers, UTF-8 strings, ASCII char, integer and raw float bit patterns, and no-op markers where appropriate. Typed string containers are supported. `item.number` counts children/pairs; `item.tag` is the implicit marker for typed containers (zero otherwise). Payload is the encoded child sequence, not expanded values. Signed integers are sign-extended 64-bit two's-complement patterns. Optimized high-precision H values and nested/container type markers are rejected.

`mulib_ubjson_put_bits` accepts explicit numeric marker and raw bits; `put_int` selects the smallest compact marker; `put_text` accepts either object key or value; `put_container` constructs a counted container with optional optimized element marker and validates its exact supplied encoded children. Untyped literal/structure marker bytes can be composed directly. No duplicate key or JSON numeric finite-value policy.

[Wire specification](https://ubjson.org/type-reference/).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
