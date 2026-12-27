# Recursive Length Prefix (RLP)

[Header](../kernels/mulib-rlp.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_rlp_next` and `mulib_rlp_validate` validate canonical RLP byte strings and recursively nested lists. The payload is raw string bytes or encoded child items. Rejects nonminimal length forms, long-form lengths below 56, and nonminimal single-byte strings. Integer meaning is application/schema-specific.

`mulib_rlp_put(b,list,data,n)` produces a string or wraps already encoded children; `mulib_rlp_put_uint` emits the canonical minimal unsigned integer convention (zero is the empty byte string). No Ethereum transaction-schema or consensus checks.

[Wire specification](https://ethereum.org/en/developers/docs/data-structures-and-encoding/rlp/).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
