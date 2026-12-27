# Bencode

[Header](../kernels/mulib-bencode.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_bencode_next` parses one canonical integer, byte string, list or dictionary from a cursor. `mulib_bencode_validate` requires one complete value. Integer digit payloads are preserved as signed ASCII decimal (arbitrary length) rather than rounded to binary64; the associated numeric field is not the integer value. Byte strings may contain any octets. Dictionaries enforce byte-string keys in strictly increasing unsigned lexicographic order, and integer/length forms reject leading zeros and negative zero.

`mulib_bencode_put_bytes`, `mulib_bencode_put_integer`, `mulib_bencode_put_container` form wire data. A container accepts pre-encoded children, verifies structure and appends atomically.

[Wire specification](https://www.bittorrent.org/beps/bep_0003.html).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
