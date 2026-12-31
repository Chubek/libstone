# mulib-pkgtransaction

`mulib_pkgtx_execute` writes checksummed, sequence-numbered intent/applied/commit records before and after each operation. `mulib_pkgtx_recover` reverses all intents for uncommitted transactions and records undo progress. The backend must keep operation IDs stable, make apply/undo idempotent and durable, and serialize transactions. Status 2 on a torn partial suffix requests truncation; full corrupt records fail closed. Define _POSIX_C_SOURCE=200809L and MULIB_PKGTX_POSIX to use fsync-backed append and fd recovery (including torn-tail truncation). The caller opens the journal exclusively with O_APPEND and makes its directory entry durable. Not a complete package file/database transaction engine.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgtransaction(unsigned *state,unsigned expected,unsigned next);
```
