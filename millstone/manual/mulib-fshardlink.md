# mulib-fshardlink

Assign stable archive inode numbers to device/inode identities.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fshardlink(const uint64_t *dev,const uint64_t *ino,size_t n,uint32_t *id);
```
