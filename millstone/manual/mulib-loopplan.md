# mulib-loopplan

Validate loop device image offset and length.

Extent planning only, no device modification.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_loopplan(uint64_t start,uint64_t length,uint64_t alignment,uint64_t limit,uint64_t *aligned);
```
