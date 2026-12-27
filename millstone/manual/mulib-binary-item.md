# Binary item and cursor primitives

[Header](../kernels/mulib-binary-item.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_bin_cursor_make(p,n)` wraps immutable caller-owned bytes; `mulib_bin_take`, `mulib_bin_uint` and `mulib_bin_octet` advance only on success. A `mulib_bin_slice` borrows bytes and their length; it need not point to a C string. `mulib_bin_item` distinguishes null, bool, unsigned and negative integers, float, text, bytes, array, map, tag, extension and simple values. Interpret numeric metadata according to each format manual. `mulib_bin_join` atomically appends a header and payload, including aliased input. `mulib_bin_put_uint` writes fixed-width little or big endian bytes. The compile-time nesting default for native codecs is 64.

A structurally validated value is not a schema-valid value. Keep the immutable source alive while using borrowed spans; don't mutate or free it through the borrowed pointer. Validate at your transport's independently selected message/byte limit. The recursive scanners perform no allocations; writer helpers may use temporary buffers.

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
