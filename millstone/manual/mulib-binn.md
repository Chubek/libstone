# Binn native items

[Header](../kernels/mulib-binn.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_binn_next/validate` understand Binn v3 length/count fields, compound types, bool/null, big-endian numeric widths, strings, blobs and user-defined scalar storage types. Extended tags remain available even where their subtype is not interpreted. Arrays, integer-keyed maps and text-keyed objects are validated structurally. Map integer IDs use the compressed signed form emitted by current upstream Binn C code (the older prose spec describes fixed DWORD IDs). `mulib_binn_get_id/get_key` permit controlled traversal of map/object payloads before reading each element.

Writers `mulib_binn_put_id/put_key/put_scalar/put_container` compose raw wire values with checked widths and lengths; user-defined compound/container types and obsolete pre-v2 blob format are unsupported. No semantic uniqueness policy on keys or interpretation of extended scalar types.

[Wire specification](https://github.com/liteserver/binn/blob/master/spec.md).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
