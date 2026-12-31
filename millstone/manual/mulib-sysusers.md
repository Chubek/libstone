# mulib-sysusers

Choose first unused UID/GID in a bounded numeric interval.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_sysusers(const uint32_t *used,size_t n,uint32_t low,uint32_t high,uint32_t *out);
```
