# mulib-repometa

Validate signed repository metadata version and expiry.

Caller authenticates the metadata before using this check.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_repometa(uint64_t version,uint64_t minimum,uint64_t expires,uint64_t now);
```
