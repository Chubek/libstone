# mulib-repofetch

Validate next resumable download range against declared object size.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_repofetch(uint64_t total,uint64_t received,uint64_t max_chunk,uint64_t *start,uint64_t *length);
```
