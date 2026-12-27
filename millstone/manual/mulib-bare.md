# BARE message encoding

[Header](../kernels/mulib-bare.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_bare_get_uint/put_uint` implement canonical unsigned 64-bit LEB128, and `get_int/put_int` implement signed ZigZag. `get_fixed/put_fixed` accept 1/2/4/8-byte little-endian fields for integer and floating-point bit patterns. `get_bool/put_bool` strictly encode 0/1; `get_bytes/put_bytes` handle variable-length bytes and UTF-8 strings. The decoder takes a caller-selected length limit. A schema supplies record layout, collection counts, enums, union and optional tags; those are composed using these primitives and exact cursor checks. No schema DSL/compiler, automatic union interpretation, or whole-record reflection.

[Wire specification](https://datatracker.ietf.org/doc/html/draft-devault-bare-15).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
