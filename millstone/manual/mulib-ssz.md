# Simple Serialize (SSZ)

[Header](../kernels/mulib-ssz.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_ssz_get_uint/put_uint` read/write little-endian fixed unsigned scalars of 1/2/4/8 bytes. `get_bool/put_bool` require canonical 0/1. `mulib_ssz_bitvector` verifies exact byte count and unused high bits; `mulib_ssz_bitlist` interprets and validates the terminating delimiter bit; `put_bitlist` emits delimiter and payload. `mulib_ssz_offsets(p,n,fixed_size,positions,count,slices)` checks the caller's schema's 32-bit little-endian reference positions, monotone offsets, first offset equal to fixed section, and returns validated variable-slice boundaries for further type-specific validation. Empty variable slices are legal.

This is a wire foundation; it does not infer a schema, decode entire schema-directed records, guarantee consensus SSZ validity, or compute hash-tree-root/Merkleization. Use explicit fixed-width byte arrays for 128/256-bit integers.

[Wire specification](https://ethereum.github.io/consensus-specs/ssz/simple-serialize/).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
