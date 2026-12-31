# mulib-cpio-fs

Determine deterministic parent-before-child archive path ordering.

Host enumeration is supplied by caller. Lexicographic sorting, no implicit metadata collection.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_cpio_fs(const char *const *paths,size_t n,size_t *order);
```
