# mulib-fat32

Classify FAT boot sector from BPB cluster count and layout.

BPB classification, not a filesystem implementation.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fat32(const unsigned char *p,size_t n,uint64_t *clusters);
```
