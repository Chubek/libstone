# mulib-fsmetadata

Check POSIX mode/type and size constraints.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fsmetadata(uint32_t mode,uint64_t size,uint32_t links);
```
