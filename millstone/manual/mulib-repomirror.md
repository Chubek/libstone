# mulib-repomirror

Rank available mirrors by measured failure count and latency.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_repomirror(const uint32_t *failures,const uint64_t *latency,const uint8_t *available,size_t n,size_t *out);
```
