# mulib-cpio-extract

Preflight CPIO extraction entries against lexical traversal and symlink ancestors.

Preflight only. Actual extraction must use descriptor-relative no-follow operations and validate filesystem state.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_cpio_extract(const char *const *paths,const uint8_t *symlink,size_t n);
```
