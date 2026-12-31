# mulib-cpio-hardlink

Select exactly one payload entry for each declared hard-link group.

Inputs describe original filesystem sizes, not decoded CPIO records. Caller handles inode/nlink emission.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_cpio_hardlink(const uint64_t *device,const uint64_t *ino,const uint32_t *size,size_t n,uint8_t *payload);
```
