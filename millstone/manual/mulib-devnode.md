# mulib-devnode

Validate a proposed char/block device node descriptor.

Validation only, no mknod.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_devnode(const char *path,uint32_t mode,uint32_t major,uint32_t minor);
```
