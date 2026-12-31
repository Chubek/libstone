# mulib-ext2

Recognize ext-family superblock and construct an explicit external image backend argument vector.

Magic recognition only. Complete on-disk read/write support requires independent filesystem tools; no structural validation.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_ext2(const unsigned char *p,size_t n);
```
