# mulib-pkgrollback

`mulib_pkgrollback_recover` delegates to the write-ahead journal recovery implementation. Committed transactions are not reversed; downgrades must be expressed as new transactions.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgrollback(unsigned *state,unsigned expected,unsigned next);
```
